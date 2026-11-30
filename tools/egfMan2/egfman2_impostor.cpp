//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - octahedral impostor baker
//////////////////////////////////////////////////////////////////////////////////

#include <imgui.h>

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "core/ConVar.h"
#include "utils/KeyValues.h"
#include "imaging/ImageLoader.h"

#include "studio/StudioCache.h"
#include "studio/StudioGeom.h"
#include "materialsystem1/IMaterialSystem.h"

#include "egfman2_impostor.h"

static constexpr const char* s_impostorPathsFile = "ImpostorPaths.cfg";
static constexpr const char* s_impostorMaterialsDir = "materialsSRC";
static constexpr const int s_impostorDilatePasses = 16;
static constexpr const int s_impostorAlphaThreshold = 128;
static constexpr const int s_impostorMaxAtlasSizes[] = { 1024, 2048, 4096, 8192 };
static constexpr const float s_impostorDefaultFluffyScale = 0.85f;	// Skinned shader default

DECLARE_CVAR_CLAMP(egfman_impDistance, "100", 1.0f, 100000.0f, "Impostor baker: LOD switch distance", CV_ARCHIVE);
DECLARE_CVAR_CLAMP(egfman_impTexelsPerMeter, "8", 0.5f, 256.0f, "Impostor baker: atlas texels per meter of the model diameter in a frame", CV_ARCHIVE);
DECLARE_CVAR_CLAMP(egfman_impMaxAtlasSize, "4096", 64.0f, 8192.0f, "Impostor baker: largest atlas size", CV_ARCHIVE);
DECLARE_CVAR_CLAMP(egfman_impFrames, "12", 2.0f, 32.0f, "Impostor baker: frames per atlas side", CV_ARCHIVE);
DECLARE_CVAR_CLAMP(egfman_impSlices, "8", 1.0f, 32.0f, "Impostor baker: horizontal slices of the impostor quad", CV_ARCHIVE);
DECLARE_CVAR(egfman_impHemi, "1", "Impostor baker: frames of the upper hemisphere only", CV_ARCHIVE);
DECLARE_CVAR(egfman_impTexCooker, "1", "Impostor baker: convert the baked materials with TexCooker", CV_ARCHIVE);
DECLARE_CVAR(egfman_impTexCookerTarget, "PC", "Impostor baker: TexCooker target", CV_ARCHIVE);

CImpostorBaker g_impostorBaker;

//-------------------------------------------------------------------------------------------------
// must match Impostor_GridToDir and Impostor_FrameBasis of shadersSRC/common/impostor.h

static Vector3D ImpostorGridToDir(const Vector2D& grid, bool hemi)
{
	const Vector2D g = grid * 2.0f - 1.0f;
	if (hemi)
	{
		const Vector2D xz = Vector2D(g.x + g.y, g.x - g.y) * 0.5f;
		return normalize(Vector3D(xz.x, 1.0f - fabsf(xz.x) - fabsf(xz.y), xz.y));
	}

	const float y = 1.0f - fabsf(g.x) - fabsf(g.y);
	Vector2D xz = g;
	if (y < 0.0f)
		xz = Vector2D((1.0f - fabsf(g.y)) * (g.x >= 0.0f ? 1.0f : -1.0f), (1.0f - fabsf(g.x)) * (g.y >= 0.0f ? 1.0f : -1.0f));
	return normalize(Vector3D(xz.x, y, xz.y));
}

static void ImpostorFrameBasis(const Vector3D& dir, Vector3D& right, Vector3D& up)
{
	const Vector3D refUp = fabsf(dir.y) > 0.999f ? Vector3D(0.0f, 0.0f, 1.0f) : Vector3D(0.0f, 1.0f, 0.0f);
	right = normalize(cross(dir, refUp));
	up = cross(right, dir);
}

//-------------------------------------------------------------------------------------------------

static bool ImpostorReadbackTarget(ITexture* texture, CImage& image)
{
	const int width = texture->GetWidth();
	const int height = texture->GetHeight();

	ITexture::LockInOutData lockData(TEXLOCK_READONLY, IAARectangle(0, 0, width, height));
	if (!texture->Lock(lockData))
		return false;

	ubyte* pixels = image.Create(FORMAT_RGBA8, width, height, 1, 1);
	const ubyte* lockPixels = static_cast<const ubyte*>(lockData.lockData);
	for (int y = 0; y < height; ++y)
		memcpy(pixels + y * width * 4, lockPixels + y * lockData.lockPitch, width * 4);

	texture->Unlock();
	return true;
}

// first texel of the frame cell: cells have fractional size, a texel belongs to the cell of its center
static int ImpostorCellStart(int cellIdx, float cellSize)
{
	return static_cast<int>(ceilf(cellIdx * cellSize - 0.5f));
}

// spreads the colors of the covered texels to the empty ones within the frame cells, so filtering and
// mip maps don't bring the background color to the silhouette
static void ImpostorDilate(CImage& albedo, CImage& normal, int frames)
{
	const int size = albedo.GetWidth();
	const float cellSize = size / static_cast<float>(frames);

	Array<int> cellOf(PP_SL);
	cellOf.setNum(size);
	for (int i = 0; i < size; ++i)
		cellOf[i] = static_cast<int>((i + 0.5f) / cellSize);

	ubyte* albedoPixels = albedo.GetPixels();
	ubyte* normalPixels = normal.GetPixels();

	Array<ubyte> filled(PP_SL);
	filled.setNum(size * size);
	for (int i = 0; i < size * size; ++i)
		filled[i] = albedoPixels[i * 4 + 3] >= s_impostorAlphaThreshold;

	Array<ubyte> newFilled(PP_SL);
	newFilled.setNum(size * size);
	memcpy(newFilled.ptr(), filled.ptr(), filled.numElem());

	static const IVector2D s_neighbors[] = { IVector2D(-1, 0), IVector2D(1, 0), IVector2D(0, -1), IVector2D(0, 1) };
	for (int pass = 0; pass < s_impostorDilatePasses; ++pass)
	{
		bool changed = false;
		for (int y = 0; y < size; ++y)
		{
			for (int x = 0; x < size; ++x)
			{
				const int idx = y * size + x;
				if (filled[idx])
					continue;

				int albedoSum[3]{ 0 };
				int normalSum[4]{ 0 };
				int count = 0;
				for (const IVector2D& ofs : s_neighbors)
				{
					const int nx = x + ofs.x;
					const int ny = y + ofs.y;
					if (nx < 0 || ny < 0 || nx >= size || ny >= size)
						continue;
					if (cellOf[nx] != cellOf[x] || cellOf[ny] != cellOf[y])
						continue;

					const int nIdx = ny * size + nx;
					if (!filled[nIdx])
						continue;

					for (int c = 0; c < 3; ++c)
						albedoSum[c] += albedoPixels[nIdx * 4 + c];
					for (int c = 0; c < 4; ++c)
						normalSum[c] += normalPixels[nIdx * 4 + c];
					++count;
				}

				if (!count)
					continue;

				// the dilated texels stay transparent
				for (int c = 0; c < 3; ++c)
					albedoPixels[idx * 4 + c] = static_cast<ubyte>(albedoSum[c] / count);
				for (int c = 0; c < 4; ++c)
					normalPixels[idx * 4 + c] = static_cast<ubyte>(normalSum[c] / count);

				newFilled[idx] = 1;
				changed = true;
			}
		}

		memcpy(filled.ptr(), newFilled.ptr(), filled.numElem());
		if (!changed)
			break;
	}
}

// texel (slice, frame): [min, max] u of the covered texels in the slice of the frame cell, see Impostor_MakeVertex
static void ImpostorMakeSlices(const CImage& albedo, int frames, int slices, CImage& sliceImage)
{
	const int size = albedo.GetWidth();
	const float cellSize = size / static_cast<float>(frames);
	const ubyte* albedoPixels = albedo.GetPixels();

	ubyte* slicePixels = sliceImage.Create(FORMAT_RGBA8, slices, frames * frames, 1, 1);
	for (int fy = 0; fy < frames; ++fy)
	{
		for (int fx = 0; fx < frames; ++fx)
		{
			const int cellX0 = ImpostorCellStart(fx, cellSize);
			const int cellX1 = ImpostorCellStart(fx + 1, cellSize);
			const float cellY = fy * cellSize;

			for (int s = 0; s < slices; ++s)
			{
				const int y0 = static_cast<int>(ceilf(cellY + s * cellSize / slices - 0.5f));
				const int y1 = static_cast<int>(ceilf(cellY + (s + 1) * cellSize / slices - 0.5f));

				int minX = cellX1;
				int maxX = cellX0 - 1;
				for (int y = y0; y < y1; ++y)
				{
					for (int x = cellX0; x < cellX1; ++x)
					{
						if (albedoPixels[(y * size + x) * 4 + 3] < s_impostorAlphaThreshold)
							continue;
						minX = min(minX, x);
						maxX = max(maxX, x);
					}
				}

				ubyte* texel = slicePixels + ((fy * frames + fx) * slices + s) * 4;
				if (minX <= maxX)
				{
					const float minU = clamp((minX - fx * cellSize) / cellSize, 0.0f, 1.0f);
					const float maxU = clamp((maxX + 1 - fx * cellSize) / cellSize, 0.0f, 1.0f);

					// rounded outwards
					texel[0] = static_cast<ubyte>(floorf(minU * 255.0f));
					texel[1] = static_cast<ubyte>(ceilf(maxU * 255.0f));
				}
				else
				{
					texel[0] = 255;
					texel[1] = 0;
				}
				texel[2] = 0;
				texel[3] = 255;
			}
		}
	}
}

static bool ImpostorSaveImage(const CImage& image, const EqString& fileName)
{
	g_fileSystem->MakeDir(fnmPathStripName(fileName), SP_MOD);
	if (image.SaveImage(fileName, SP_MOD))
		return true;

	MsgError("Can't write '%s' (read-only file under version control?)\n", fileName.ToCString());
	return false;
}

static bool ImpostorSaveKV(const KVSection& kvs, const EqString& fileName)
{
	g_fileSystem->MakeDir(fnmPathStripName(fileName), SP_MOD);
	IFileStreamPtr stream = g_fileSystem->Open(fileName, FS_OPEN_WRITE, SP_MOD);
	if (!stream)
	{
		MsgError("Can't write '%s' (read-only file under version control?)\n", fileName.ToCString());
		return false;
	}

	KeyValues::WriteText(stream, kvs);
	return true;
}

static void ImpostorAddTexture(KVSection& section, const char* name, const EqString& texturePath, const char* usage)
{
	KVSection& textureKey = section.CreateSection(name);
	textureKey.AddValue(texturePath.ToCString());
	textureKey.AddValue(EqString::Format("usage:%s", usage));
}

// leaf quads of FluffyTree materials face the camera (fluffy_tree_vs.h), 0 for other materials
static float ImpostorFluffyScale(IMaterial* material)
{
	const MatIntProxy fluffyVar = material->FindMaterialVar("FluffyTree");
	if (!fluffyVar.IsValid() || !fluffyVar.Get())
		return 0.0f;

	const MatFloatProxy scaleVar = material->FindMaterialVar("FluffyScale");
	return scaleVar.IsValid() ? scaleVar.Get() : s_impostorDefaultFluffyScale;
}

// the model or all models in the directory and its subdirectories
static void ImpostorCollectModels(const EqString& path, Array<EqString>& models)
{
	if (fnmPathExtractExt(path) == "egf")
	{
		models.addUnique(path);
		return;
	}

	Array<EqString> dirs(PP_SL);
	dirs.append(path);
	while (dirs.numElem())
	{
		const EqString dirPath = dirs.popBack();

		CFileSystemFind fsFind(EqString::Format("%s/*", dirPath.ToCString()), SP_MOD);
		while (fsFind.Next())
		{
			const EqStringRef name = fsFind.GetPath();
			if (name[0] == '.')
				continue;

			const EqString filePath = fnmPathCombine(dirPath, name);
			if (fsFind.IsDirectory())
				dirs.append(filePath);
			else if (fnmPathExtractExt(name) == "egf")
				models.addUnique(filePath);
		}
	}
}

//-------------------------------------------------------------------------------------------------

void CImpostorBaker::Shutdown()
{
	m_queue.clear(true);
	m_paths.clear(true);
	m_bakedMaterials.clear(true);
	m_bakeMaterials.clear(true);
	m_albedoTarget = nullptr;
	m_normalTarget = nullptr;
	m_depthTarget = nullptr;
	m_pathsLoaded = false;
}

void CImpostorBaker::QueuePaths(ArrayCRef<EqString> paths)
{
	for (const EqString& path : paths)
		ImpostorCollectModels(path, m_queue);

	// all models are loaded at once by the loader jobs, PreloadQueue waits for them
	for (const EqString& modelPath : m_queue)
		g_studioCache->PrecacheModel(modelPath);
}

// returns true when the queued models, their materials and bake materials are loaded
bool CImpostorBaker::PreloadQueue()
{
	m_loadingModels = 0;
	m_loadingMaterials = 0;

	const auto isLoading = [](const IMaterial* material) {
		const EMaterialLoadingState state = material->GetState();
		return state == MATERIAL_LOAD_NEED_LOAD || state == MATERIAL_LOAD_INQUEUE;
	};

	for (const EqString& modelPath : m_queue)
	{
		const int cacheIdx = g_studioCache->PrecacheModel(modelPath);
		if (cacheIdx == STUDIOCACHE_INVALID_IDX)
			continue;

		// models with errors are reported by RenderModel
		const CEqStudioGeom* geom = g_studioCache->GetModel(cacheIdx);
		const EModelLoadingState modelState = geom->GetLoadingState();
		if (modelState == MODEL_LOAD_IN_PROGRESS)
			++m_loadingModels;
		if (modelState != MODEL_LOAD_OK)
			continue;

		// textures are loaded with the material, bake materials need loaded model materials
		for (const IMaterialPtr& material : geom->GetMaterials(0))
		{
			g_matSystem->QueueLoading(material);
			if (isLoading(material))
			{
				++m_loadingMaterials;
				continue;
			}

			if (isLoading(GetBakeMaterial(material)))
				++m_loadingMaterials;
		}
	}

	return !m_loadingModels && !m_loadingMaterials;
}

// model or directory of a ImpostorPaths.cfg line, empty for comments
static EqString ImpostorParsePathLine(EqStringRef lineRef)
{
	const int commentIdx = lineRef.Find("//");
	if (commentIdx != -1)
		lineRef = lineRef.Left(commentIdx);

	EqString line(lineRef.TrimSpaces());
	fnmPathFixSeparators(line);

	// directories may be written with the separator at the end
	while (line.Length() && line[line.Length() - 1] == CORRECT_PATH_SEPARATOR)
		line = line.Left(line.Length() - 1);

	return line;
}

CImpostorBaker::EPathState CImpostorBaker::GetPathState(const EqString& path)
{
	if (!m_pathsLoaded)
		LoadPaths();

	EqString fixedPath(path);
	fnmPathFixSeparators(fixedPath);

	EPathState state = PATH_NOT_LISTED;
	for (const PathEntry& entry : m_paths)
	{
		if (!entry.path.CompareCaseIns(fixedPath))
			return PATH_LISTED;

		const int entryLength = entry.path.Length();
		if (fixedPath.Length() > entryLength && fixedPath[entryLength] == CORRECT_PATH_SEPARATOR
			&& !fixedPath.Left(entryLength).CompareCaseIns(entry.path))
		{
			state = PATH_IN_LISTED_DIR;
		}
	}
	return state;
}

bool CImpostorBaker::ReadPathsFile(EqString& content) const
{
	VSSize fileSize = 0;
	ubyte* fileData = g_fileSystem->GetFileBuffer(s_impostorPathsFile, &fileSize, SP_MOD);
	if (!fileData)
		return false;

	content.Assign(reinterpret_cast<const char*>(fileData), static_cast<int>(fileSize));
	PPFree(fileData);
	return true;
}

bool CImpostorBaker::WritePathsFile(const EqString& content) const
{
	IFileStreamPtr stream = g_fileSystem->Open(s_impostorPathsFile, FS_OPEN_WRITE, SP_MOD);
	if (!stream)
	{
		MsgError("Can't write '%s' (read-only file under version control?)\n", s_impostorPathsFile);
		return false;
	}

	stream->Write(content.ToCString(), 1, content.Length());
	return true;
}

void CImpostorBaker::AddToPathsFile(ArrayCRef<EqString> paths)
{
	EqString text;
	for (const EqString& path : paths)
	{
		if (GetPathState(path) != PATH_LISTED)
			text.Append(EqString::Format("%s\n", path.ToCString()));
	}

	if (!text.Length())
		return;

	EqString content;
	ReadPathsFile(content);

	// the last line of the file may have no line end
	if (content.Length() && content[content.Length() - 1] != '\n')
		content.Append("\n");
	content.Append(text);

	if (WritePathsFile(content))
		LoadPaths();
}

void CImpostorBaker::RemoveFromPathsFile(const EqString& path)
{
	EqString content;
	if (!ReadPathsFile(content))
		return;

	EqString fixedPath(path);
	fnmPathFixSeparators(fixedPath);

	// other lines and comments are kept as they are
	EqString newContent;
	int lineStart = 0;
	while (lineStart < content.Length())
	{
		int lineEnd = content.Find("\n", false, lineStart);
		lineEnd = (lineEnd == -1) ? content.Length() : lineEnd + 1;

		const EqString line(content.Mid(lineStart, lineEnd - lineStart));
		lineStart = lineEnd;

		if (!ImpostorParsePathLine(line).CompareCaseIns(fixedPath))
			continue;

		newContent.Append(line);
	}

	if (newContent.Length() == content.Length())
		return;

	if (WritePathsFile(newContent))
		LoadPaths();
}

void CImpostorBaker::LoadPaths()
{
	m_paths.clear();
	m_pathsLoaded = true;

	EqString text;
	if (!ReadPathsFile(text))
	{
		MsgWarning("%s is not found in the game directory\n", s_impostorPathsFile);
		return;
	}

	// one model or directory per line, '//' comments
	int lineStart = 0;
	while (lineStart < text.Length())
	{
		int lineEnd = text.Find("\n", false, lineStart);
		if (lineEnd == -1)
			lineEnd = text.Length();

		const EqString line = ImpostorParsePathLine(text.Mid(lineStart, lineEnd - lineStart));
		lineStart = lineEnd + 1;

		if (!line.Length())
			continue;

		PathEntry& entry = m_paths.append();
		entry.path = line;
		ImpostorCollectModels(line, entry.models);
	}
}

bool CImpostorBaker::PopBakeFinished()
{
	const bool finished = m_bakeFinished;
	m_bakeFinished = false;
	return finished;
}

IMaterialPtr CImpostorBaker::GetBakeMaterial(IMaterial* material)
{
	const int nameHash = StringId24(material->GetName(), true);
	auto it = m_bakeMaterials.find(nameHash);
	if (!it.atEnd())
		return *it;

	// texture and alpha test of the model material, loaded by PreloadQueue
	g_matSystem->QueueLoading(IMaterialPtr(material));
	material->WaitForLoading();
	MatStringProxy baseTextureVar = material->FindMaterialVar("BaseTexture");
	const bool alphaTest = (material->GetFlags() & (MATERIAL_FLAG_ALPHATESTED | MATERIAL_FLAG_TRANSPARENT)) != 0;

	const float fluffyScale = ImpostorFluffyScale(material);

	KVSection shaderSec;
	shaderSec.SetName("ImpostorBake");
	if (baseTextureVar.IsValid())
		shaderSec.SetKey("BaseTexture", baseTextureVar.Get().ToCString());
	shaderSec.SetKey("AlphaTest", alphaTest);
	if (fluffyScale > 0.0f)
	{
		shaderSec.SetKey("FluffyTree", true);
		shaderSec.SetKey("FluffyScale", fluffyScale);
	}

	IMaterialPtr bakeMaterial = g_matSystem->CreateMaterial(EqString::Format("_impostorBake_%s", material->GetName()), &shaderSec);
	g_matSystem->QueueLoading(bakeMaterial);

	m_bakeMaterials.insert(nameHash, bakeMaterial);
	return bakeMaterial;
}

bool CImpostorBaker::RenderModel(const EqString& modelPath)
{
	const int cacheIdx = g_studioCache->PrecacheModel(modelPath);
	if (cacheIdx == STUDIOCACHE_INVALID_IDX)
	{
		MsgError("Impostor: can't open %s\n", modelPath.ToCString());
		return false;
	}

	CEqStudioGeom* geom = g_studioCache->GetModel(cacheIdx);
	EGF_LOADING_CRITICAL_SECTION(geom);
	if (geom->GetLoadingState() != MODEL_LOAD_OK)
		return false;

	m_bakeSettings.distance = egfman_impDistance.GetFloat();
	m_bakeSettings.texelsPerMeter = egfman_impTexelsPerMeter.GetFloat();
	m_bakeSettings.frames = egfman_impFrames.GetInt();
	m_bakeSettings.slices = egfman_impSlices.GetInt();
	m_bakeSettings.hemi = egfman_impHemi.GetBool();

	m_bakeSettings.texelsPerMeter = max(m_bakeSettings.texelsPerMeter, 0.5f);
	m_bakeSettings.frames = clamp(m_bakeSettings.frames, 2, 32);
	m_bakeSettings.slices = clamp(m_bakeSettings.slices, 1, 32);

	// loads the model materials, fluffy leaf quads are moved by up to FluffyScale along both frame axes
	float fluffyExtent = 0.0f;
	for (const IMaterialPtr& material : geom->GetMaterials(0))
	{
		GetBakeMaterial(material)->WaitForLoading();
		fluffyExtent = max(fluffyExtent, ImpostorFluffyScale(material) * sqrtf(2.0f));
	}

	const BoundingBox& bbox = geom->GetBoundingBox();
	const float radius = max(length(bbox.GetSize()) * 0.5f + fluffyExtent, 0.01f);
	m_bakeSphere = Vector4D(bbox.GetCenter(), radius);

	// frame cell covers the diameter; readback of the WebGPU renderer copies rows aligned to 256 bytes
	const int maxAtlasSize = egfman_impMaxAtlasSize.GetInt() & ~63;
	const int wantedAtlasSize = static_cast<int>(ceilf(radius * 2.0f * m_bakeSettings.texelsPerMeter * m_bakeSettings.frames));
	m_bakeAtlasSize = clamp((wantedAtlasSize + 63) & ~63, 64, max(maxAtlasSize, 64));

	// targets are created once and resized: a new target with the same name can't be created
	// while the old one is alive
	const int atlasSize = m_bakeAtlasSize;
	if (m_albedoTarget)
	{
		const TextureExtent targetSize{ atlasSize, atlasSize, 1 };
		g_renderAPI->ResizeRenderTarget(m_albedoTarget, targetSize);
		g_renderAPI->ResizeRenderTarget(m_normalTarget, targetSize);
		g_renderAPI->ResizeRenderTarget(m_depthTarget, targetSize);
	}
	else
	{
		m_albedoTarget = g_renderAPI->CreateRenderTarget(Builder<TextureDesc>()
			.Name("_impostorBakeAlbedo")
			.Format(FORMAT_RGBA8)
			.Size(atlasSize, atlasSize)
			.Flags(TEXFLAG_COPY_SRC)
			.End());
		m_normalTarget = g_renderAPI->CreateRenderTarget(Builder<TextureDesc>()
			.Name("_impostorBakeNormal")
			.Format(FORMAT_RGBA8)
			.Size(atlasSize, atlasSize)
			.Flags(TEXFLAG_COPY_SRC)
			.End());
		m_depthTarget = g_renderAPI->CreateRenderTarget(Builder<TextureDesc>()
			.Name("_impostorBakeDepth")
			.Format(g_matSystem->GetDefaultDepthBuffer()->GetFormat())
			.Size(atlasSize, atlasSize)
			.End());
	}

	IGPURenderPassRecorderPtr rendPass = g_renderAPI->BeginRenderPass(
		Builder<RenderPassDesc>()
		.ColorTarget(m_albedoTarget, true, MColor(0.0f, 0.0f, 0.0f, 0.0f))
		.ColorTarget(m_normalTarget, true, MColor(0.5f, 0.5f, 1.0f, 0.5f))
		.DepthStencilTarget(m_depthTarget)
		.DepthClear()
		.End()
	);

	// the frames are rendered once, so pipelines are created right away
	RenderPassContext passContext(rendPass, nullptr, true);
	passContext.beforeMaterialSetup = [this](IMaterial* material) -> IMaterial* {
		auto it = m_bakeMaterials.find(StringId24(material->GetName(), true));
		return it.atEnd() ? nullptr : it.value().Ptr();
	};

	// all body groups of the bind pose at the first LOD
	CEqStudioGeom::DrawProps drawProps;
	drawProps.bodyGroupFlags = -1;
	drawProps.lod = 0;
	drawProps.materialFlags = MATERIAL_FLAG_INVISIBLE;
	drawProps.excludeMaterialFlags = true;

	MeshInstanceData instData;
	instData.count = 1;

	const int frames = m_bakeSettings.frames;
	const float cellSize = atlasSize / static_cast<float>(frames);
	const Vector3D center = m_bakeSphere.xyz();

	// depth range 0..1 covers the bounding sphere, the frame plane is at 0.5
	const Matrix4x4 projMat = orthoMatrixR(-radius, radius, -radius, radius, radius, radius * 3.0f);
	g_matSystem->SetMatrix(MATRIXMODE_PROJECTION, projMat);
	g_matSystem->SetMatrix(MATRIXMODE_WORLD, identity4);

	for (int fy = 0; fy < frames; ++fy)
	{
		for (int fx = 0; fx < frames; ++fx)
		{
			const Vector3D dir = ImpostorGridToDir(Vector2D(fx, fy) / static_cast<float>(frames - 1), m_bakeSettings.hemi);
			Vector3D right, up;
			ImpostorFrameBasis(dir, right, up);

			const Vector3D look = -dir;
			const Vector3D eye = center + dir * radius * 2.0f;
			const Matrix4x4 viewMat(
				Vector4D(right, -dot(right, eye)),
				Vector4D(up, -dot(up, eye)),
				Vector4D(look, -dot(look, eye)),
				Vector4D(0.0f, 0.0f, 0.0f, 1.0f));
			g_matSystem->SetMatrix(MATRIXMODE_VIEW, viewMat);

			rendPass->SetViewport(AARectangle(fx * cellSize, fy * cellSize, (fx + 1) * cellSize, (fy + 1) * cellSize), 0.0f, 1.0f);
			geom->Draw(drawProps, instData, passContext);
		}
	}

	g_matSystem->QueueCommandBuffer(rendPass->End());
	return true;
}

bool CImpostorBaker::ReadbackModel(const EqString& modelPath)
{
	CImage albedo;
	CImage normal;
	if (!ImpostorReadbackTarget(m_albedoTarget, albedo) || !ImpostorReadbackTarget(m_normalTarget, normal))
	{
		MsgError("Impostor: can't read back atlas of %s\n", modelPath.ToCString());
		return false;
	}

	const ImpostorBakeSettings& settings = m_bakeSettings;

	CImage slices;
	ImpostorMakeSlices(albedo, settings.frames, settings.slices, slices);
	ImpostorDilate(albedo, normal, settings.frames);

	// models/trees/tree.egf -> models/trees/tree_imp
	const EqString materialName = EqString(fnmPathStripExt(modelPath)) + "_imp";
	const EqString srcPath = fnmPathCombine(s_impostorMaterialsDir, materialName);

	bool saved = ImpostorSaveImage(albedo, srcPath + "_albedo.tga");
	saved = ImpostorSaveImage(normal, srcPath + "_normal.tga") && saved;
	saved = ImpostorSaveImage(slices, srcPath + "_slices.tga") && saved;

	{
		KVSection matKvs;
		KVSection& shaderSec = matKvs.CreateSection("Impostor");
		ImpostorAddTexture(shaderSec, "BaseTexture", materialName + "_albedo", "diffuse_alphatest");
		ImpostorAddTexture(shaderSec, "NormalTexture", materialName + "_normal", "impostor_normal");
		ImpostorAddTexture(shaderSec, "SliceTexture", materialName + "_slices", "gradients");
		// material vars take only the first value, vectors are strings
		shaderSec.SetKey("ImpostorCenter", EqString::Format("[%g %g %g]", m_bakeSphere.x, m_bakeSphere.y, m_bakeSphere.z).ToCString());
		shaderSec.SetKey("ImpostorRadius", m_bakeSphere.w);
		shaderSec.SetKey("ImpostorFrames", settings.frames);
		shaderSec.SetKey("ImpostorHemi", settings.hemi);
		shaderSec.SetKey("ImpostorSlices", settings.slices);
		shaderSec.SetKey("Address", "clamp");
		// shadows are drawn by the game ImpostorShadowBuild shader
		saved = ImpostorSaveKV(matKvs, srcPath + ".mat") && saved;
	}

	{
		KVSection impKvs;
		impKvs.SetKey("distance", settings.distance);
		impKvs.SetKey("material", materialName.ToCString());
		impKvs.SetKey("atlas", materialName.ToCString());
		impKvs.SetKey("frames", settings.frames);
		impKvs.SetKey("hemi", settings.hemi);
		impKvs.SetKey("texelsPerMeter", settings.texelsPerMeter);
		impKvs.SetKey("size", m_bakeAtlasSize);	// informative, made from texelsPerMeter
		impKvs.SetKey("slices", settings.slices);
		saved = ImpostorSaveKV(impKvs, EqString(fnmPathApplyExt(modelPath, s_egfImpostorExt))) && saved;
	}

	if (saved)
	{
		m_bakedMaterials.append(materialName);
		MsgInfo("Impostor: baked %s (%d frames, atlas %d)\n", modelPath.ToCString(), settings.frames * settings.frames, m_bakeAtlasSize);
	}
	return saved;
}

void CImpostorBaker::RunTexCooker()
{
	// only the baked materials, a full conversion takes minutes.
	// The list goes through a file in the system temp directory: the command line is limited and
	// a file in the game directory would go to source control
	const char* tempDir = getenv("TEMP");
	if (!tempDir)
		tempDir = getenv("TMPDIR");
	const EqString listFileName = fnmPathCombine(tempDir ? tempDir : "/tmp", "egfman2_impostor_materials.txt");

	IFileStreamPtr listStream = g_fileSystem->Open(listFileName, FS_OPEN_WRITE, SP_DIRECT);
	if (!listStream)
	{
		MsgError("Can't write TexCooker material list '%s'\n", listFileName.ToCString());
		return;
	}

	for (const EqString& materialName : m_bakedMaterials)
		listStream->Print("%s\n", materialName.ToCString());
	listStream = nullptr;

	const EqString cmdLine(EqString::Format("texcooker.exe -target %s -materialList \"%s\"", egfman_impTexCookerTarget.GetString(), listFileName.ToCString()));

	Msg("***Starting TexCooker: %s\n", cmdLine.ToCString());

	int exitCode = 0;
	if (!RunProcessToConsole(cmdLine, exitCode))
		MsgError("Failed to run command '%s'\n", cmdLine.ToCString());
	else if (exitCode != 0)
		MsgError("Command '%s' failed with exit code %d\n", cmdLine.ToCString(), exitCode);
}

void CImpostorBaker::Update()
{
	if (!m_queue.numElem())
		return;

	const EqString& modelPath = m_queue[0];
	if (m_step == BAKE_RENDER)
	{
		// render pipelines are created by RenderModel (waitForPipelines)
		if (!PreloadQueue())
			return;

		if (RenderModel(modelPath))
		{
			// command buffers are submitted at the end of the frame
			m_step = BAKE_READBACK;
			return;
		}
	}
	else
	{
		ReadbackModel(modelPath);
		m_step = BAKE_RENDER;
	}

	m_queue.removeIndex(0);
	if (m_queue.numElem())
		return;

	if (m_bakedMaterials.numElem() && egfman_impTexCooker.GetBool())
		RunTexCooker();

	m_bakeFinished = m_bakedMaterials.numElem() > 0;
	m_bakedMaterials.clear();
}

void CImpostorBaker::DrawWindow(bool& open, const char* currentModel)
{
	if (!m_pathsLoaded)
		LoadPaths();

	ImGui::SetNextWindowSize(ImVec2(460, 520), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Impostor baker", &open))
	{
		ImGui::End();
		return;
	}

	ImGui::BeginDisabled(IsBaking());

	// settings of new impostors are archived ConVars (cfg/egfman2.cfg)
	float distance = egfman_impDistance.GetFloat();
	if (ImGui::InputFloat("Switch distance", &distance, 10.0f, 50.0f, "%.0f"))
		egfman_impDistance.SetFloat(distance);

	int frames = egfman_impFrames.GetInt();
	if (ImGui::SliderInt("Frames per side", &frames, 2, 32))
		egfman_impFrames.SetInt(frames);

	bool hemi = egfman_impHemi.GetBool();
	if (ImGui::Checkbox("Upper hemisphere only", &hemi))
		egfman_impHemi.SetBool(hemi);

	float texelsPerMeter = egfman_impTexelsPerMeter.GetFloat();
	if (ImGui::InputFloat("Texels per meter", &texelsPerMeter, 1.0f, 4.0f, "%.1f"))
		egfman_impTexelsPerMeter.SetFloat(texelsPerMeter);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Atlas size is frames * model diameter * texels per meter, rounded up to 64");

	int maxSizeIdx = 0;
	for (int i = 0; i < elementsOf(s_impostorMaxAtlasSizes); ++i)
	{
		if (s_impostorMaxAtlasSizes[i] <= egfman_impMaxAtlasSize.GetInt())
			maxSizeIdx = i;
	}
	if (ImGui::Combo("Max atlas size", &maxSizeIdx, "1024\0" "2048\0" "4096\0" "8192\0"))
		egfman_impMaxAtlasSize.SetInt(s_impostorMaxAtlasSizes[maxSizeIdx]);

	int slices = egfman_impSlices.GetInt();
	if (ImGui::SliderInt("Slices", &slices, 1, 32))
		egfman_impSlices.SetInt(slices);

	bool runTexCooker = egfman_impTexCooker.GetBool();
	if (ImGui::Checkbox("Run TexCooker after baking", &runTexCooker))
		egfman_impTexCooker.SetBool(runTexCooker);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(80.0f);

	char texCookerTarget[32]{};
	strncpy(texCookerTarget, egfman_impTexCookerTarget.GetString(), sizeof(texCookerTarget) - 1);
	if (ImGui::InputText("target", texCookerTarget, sizeof(texCookerTarget)))
		egfman_impTexCookerTarget.SetValue(texCookerTarget);

	ImGui::Separator();
	ImGui::TextUnformatted(s_impostorPathsFile);
	ImGui::SameLine();
	if (ImGui::SmallButton("Reload"))
		LoadPaths();

	if (ImGui::BeginChild("##impostorPaths", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 2), true))
	{
		for (PathEntry& entry : m_paths)
		{
			ImGui::PushID(&entry);
			ImGui::Checkbox(entry.path.ToCString(), &entry.selected);
			ImGui::SameLine();
			ImGui::TextDisabled("(%d models)", entry.models.numElem());
			ImGui::PopID();
		}
	}
	ImGui::EndChild();

	ImGui::BeginDisabled(!m_paths.numElem());
	if (ImGui::Button("Bake all"))
	{
		for (const PathEntry& entry : m_paths)
			QueuePaths(entry.models);
	}
	ImGui::EndDisabled();

	ImGui::SameLine();
	if (ImGui::Button("Bake selected"))
	{
		for (const PathEntry& entry : m_paths)
		{
			if (entry.selected)
				QueuePaths(entry.models);
		}
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(!currentModel);
	if (ImGui::Button("Bake current model"))
	{
		const EqString modelPath(currentModel);
		QueuePaths(ArrayCRef<EqString>(&modelPath, 1));
	}
	ImGui::EndDisabled();

	ImGui::EndDisabled();

	if (IsBaking())
	{
		if (m_loadingModels || m_loadingMaterials)
			ImGui::Text("Loading %d models, %d materials", m_loadingModels, m_loadingMaterials);
		else
			ImGui::Text("Baking %s, %d left", m_queue[0].ToCString(), m_queue.numElem());
	}

	ImGui::End();
}
