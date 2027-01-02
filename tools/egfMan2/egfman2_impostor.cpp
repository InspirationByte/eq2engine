//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - octahedral impostor baker
//////////////////////////////////////////////////////////////////////////////////

#include <imgui.h>

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "core/ICommandLine.h"
#include "core/ConVar.h"
#include "utils/KeyValues.h"
#include "imgui_backend/imgui_scale.h"
#include "imaging/ImageLoader.h"

#include "studio/StudioCache.h"
#include "studio/StudioGeom.h"
#include "materialsystem1/IMaterialSystem.h"

#include "egfman2_impostor.h"

static constexpr const char* s_impostorPathsFile = "ImpostorPaths.cfg";
static constexpr const char* s_impostorMaterialsDir = "materialsSRC";
static constexpr const char* s_impostorChangelistDesc = "+auto bake impostors";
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

static maVec3 impostorGridToDir(const maVec2& grid, bool hemi)
{
	const maVec2 g = grid * 2.0f - 1.0f;
	if (hemi)
	{
		const maVec2 xz = maVec2(g.x + g.y, g.x - g.y) * 0.5f;
		return maNormalize(maVec3(xz.x, 1.0f - maAbs(xz.x) - maAbs(xz.y), xz.y));
	}

	const float y = 1.0f - maAbs(g.x) - maAbs(g.y);
	maVec2 xz = g;
	if (y < 0.0f)
		xz = maVec2((1.0f - maAbs(g.y)) * (g.x >= 0.0f ? 1.0f : -1.0f), (1.0f - maAbs(g.x)) * (g.y >= 0.0f ? 1.0f : -1.0f));
	return maNormalize(maVec3(xz.x, y, xz.y));
}

static void impostorFrameBasis(const maVec3& dir, maVec3& right, maVec3& up)
{
	const maVec3 refUp = maAbs(dir.y) > 0.999f ? maVec3(0.0f, 0.0f, 1.0f) : maVec3(0.0f, 1.0f, 0.0f);
	right = maNormalize(maCross(dir, refUp));
	up = maCross(right, dir);
}

//-------------------------------------------------------------------------------------------------

static bool impostorReadbackTarget(ITexture* texture, CImage& image)
{
	const int width = texture->GetWidth();
	const int height = texture->GetHeight();

	ITexture::LockInOutData lockData(TEXLOCK_READONLY, maIntRect(0, 0, width, height));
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
static int impostorCellStart(int cellIdx, float cellSize)
{
	return static_cast<int>(maCeil(cellIdx * cellSize - 0.5f));
}

// spreads the colors of the covered texels to the empty ones within the frame cells, so filtering and
// mip maps don't bring the background color to the silhouette
static void impostorDilate(CImage& albedo, CImage& normal, int frames)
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

	static const maIntVec2 s_neighbors[] = { maIntVec2(-1, 0), maIntVec2(1, 0), maIntVec2(0, -1), maIntVec2(0, 1) };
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
				for (const maIntVec2& ofs : s_neighbors)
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
static void impostorMakeSlices(const CImage& albedo, int frames, int slices, CImage& sliceImage)
{
	const int size = albedo.GetWidth();
	const float cellSize = size / static_cast<float>(frames);
	const ubyte* albedoPixels = albedo.GetPixels();

	ubyte* slicePixels = sliceImage.Create(FORMAT_RGBA8, slices, frames * frames, 1, 1);
	for (int fy = 0; fy < frames; ++fy)
	{
		for (int fx = 0; fx < frames; ++fx)
		{
			const int cellX0 = impostorCellStart(fx, cellSize);
			const int cellX1 = impostorCellStart(fx + 1, cellSize);
			const float cellY = fy * cellSize;

			for (int s = 0; s < slices; ++s)
			{
				const int y0 = static_cast<int>(maCeil(cellY + s * cellSize / slices - 0.5f));
				const int y1 = static_cast<int>(maCeil(cellY + (s + 1) * cellSize / slices - 0.5f));

				int minX = cellX1;
				int maxX = cellX0 - 1;
				for (int y = y0; y < y1; ++y)
				{
					for (int x = cellX0; x < cellX1; ++x)
					{
						if (albedoPixels[(y * size + x) * 4 + 3] < s_impostorAlphaThreshold)
							continue;
						minX = maMin(minX, x);
						maxX = maMax(maxX, x);
					}
				}

				ubyte* texel = slicePixels + ((fy * frames + fx) * slices + s) * 4;
				if (minX <= maxX)
				{
					const float minU = maClamp((minX - fx * cellSize) / cellSize, 0.0f, 1.0f);
					const float maxU = maClamp((maxX + 1 - fx * cellSize) / cellSize, 0.0f, 1.0f);

					// rounded outwards
					texel[0] = static_cast<ubyte>(maFloor(minU * 255.0f));
					texel[1] = static_cast<ubyte>(maCeil(maxU * 255.0f));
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

static bool impostorSaveImage(const CImage& image, const EqString& fileName)
{
	g_fileSystem->MakeDir(fnmPathStripName(fileName), SP_MOD);
	if (image.SaveImage(fileName, SP_MOD))
		return true;

	MsgError("Can't write '%s' (read-only file under version control?)\n", fileName.ToCString());
	return false;
}

static bool impostorSaveKV(const KVSection& kvs, const EqString& fileName)
{
	const EqString dirName = fnmPathStripName(fileName);
	if (dirName.Length())
		g_fileSystem->MakeDir(dirName, SP_MOD);

	IFileStreamPtr stream = g_fileSystem->Open(fileName, FS_OPEN_WRITE, SP_MOD);
	if (!stream)
	{
		MsgError("Can't write '%s' (read-only file under version control?)\n", fileName.ToCString());
		return false;
	}

	KeyValues::WriteText(stream, kvs);
	return true;
}

static void impostorAddTexture(KVSection& section, const char* name, const EqString& texturePath, const char* usage)
{
	KVSection& textureKey = section.CreateSection(name);
	textureKey.AddValue(texturePath.ToCString());
	textureKey.AddValue(EqString::Format("usage:%s", usage));
}

// leaf quads of FluffyTree materials face the camera (fluffy_tree_vs.h), 0 for other materials
static float impostorFluffyScale(IMaterial* material)
{
	const MatIntProxy fluffyVar = material->FindMaterialVar("FluffyTree");
	if (!fluffyVar.IsValid() || !fluffyVar.Get())
		return 0.0f;

	const MatFloatProxy scaleVar = material->FindMaterialVar("FluffyScale");
	return scaleVar.IsValid() ? scaleVar.Get() : s_impostorDefaultFluffyScale;
}

// models/trees/tree.egf -> models/trees/tree_imp
static EqString impostorMaterialName(const EqString& modelPath)
{
	return EqString(fnmPathStripExt(modelPath)) + "_imp";
}

// the model or all models in the directory and its subdirectories
static void impostorCollectModels(const EqString& path, Array<EqString>& models)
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
	FinishSourceControl();

	m_queue.clear(true);
	m_groups.clear(true);
	m_bakedMaterials.clear(true);
	m_bakeMaterials.clear(true);
	m_albedoTarget = nullptr;
	m_normalTarget = nullptr;
	m_depthTarget = nullptr;
	m_groupsLoaded = false;
}

void CImpostorBaker::QueuePaths(ArrayCRef<EqString> paths)
{
	for (const EqString& path : paths)
		impostorCollectModels(path, m_queue);

	// all models are loaded at once by the loader jobs, PreloadQueue waits for them
	for (const EqString& modelPath : m_queue)
		g_studioCache->PrecacheModel(modelPath);
}

// source control asks the server per written file, the files of the whole queue are checked out
// with a few commands and new ones are added when the changelist scope is popped
void CImpostorBaker::PrepareOutputFiles()
{
	m_outputsPrepared = true;

	Array<EqString> fileNames(PP_SL);
	for (const EqString& modelPath : m_queue)
	{
		const EqString srcPath = fnmPathCombine(s_impostorMaterialsDir, impostorMaterialName(modelPath));
		fileNames.append(srcPath + "_albedo.tga");
		fileNames.append(srcPath + "_normal.tga");
		fileNames.append(srcPath + "_slices.tga");
		fileNames.append(srcPath + ".mat");
		fileNames.append(EqString(fnmPathApplyExt(modelPath, s_egfImpostorExt)));
	}

	g_fileSystem->PrepareSourceControlFiles(fileNames, SP_MOD);
}

void CImpostorBaker::FinishSourceControl()
{
	m_outputsPrepared = false;
	if (!m_sourceControlScope)
		return;

	m_sourceControlScope = false;
	g_fileSystem->PopSourceControlChangelist();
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

// paths of ImpostorPaths.cfg and of the browser are compared with '/' separators and without the last one
static EqString impostorFixPath(EqStringRef pathRef)
{
	EqString path(pathRef.TrimSpaces());
	path.ReplaceChar('\\', '/');
	while (path.Length() && path[path.Length() - 1] == '/')
		path = path.Left(path.Length() - 1);
	return path;
}

static void impostorGetDefaultSettings(ImpostorBakeSettings& settings)
{
	settings.distance = egfman_impDistance.GetFloat();
	settings.texelsPerMeter = egfman_impTexelsPerMeter.GetFloat();
	settings.frames = egfman_impFrames.GetInt();
	settings.slices = egfman_impSlices.GetInt();
	settings.hemi = egfman_impHemi.GetBool();
}

static void impostorSetDefaultSettings(const ImpostorBakeSettings& settings)
{
	egfman_impDistance.SetFloat(settings.distance);
	egfman_impTexelsPerMeter.SetFloat(settings.texelsPerMeter);
	egfman_impFrames.SetInt(settings.frames);
	egfman_impSlices.SetInt(settings.slices);
	egfman_impHemi.SetBool(settings.hemi);
}

// keys missing in the section keep the values of settings
static void impostorReadSettings(const KVSection& section, ImpostorBakeSettings& settings)
{
	settings.distance = KV_GetValueFloat(section.FindSection("distance"), 0, settings.distance);
	settings.texelsPerMeter = KV_GetValueFloat(section.FindSection("texelsPerMeter"), 0, settings.texelsPerMeter);
	settings.frames = KV_GetValueInt(section.FindSection("frames"), 0, settings.frames);
	settings.slices = KV_GetValueInt(section.FindSection("slices"), 0, settings.slices);
	settings.hemi = KV_GetValueBool(section.FindSection("hemi"), 0, settings.hemi);
}

static void impostorWriteSettings(KVSection& section, const ImpostorBakeSettings& settings)
{
	section.SetKey("distance", settings.distance);
	section.SetKey("texelsPerMeter", settings.texelsPerMeter);
	section.SetKey("frames", settings.frames);
	section.SetKey("slices", settings.slices);
	section.SetKey("hemi", settings.hemi);
}

static void impostorClampSettings(ImpostorBakeSettings& settings)
{
	settings.distance = maMax(settings.distance, 1.0f);
	settings.texelsPerMeter = maMax(settings.texelsPerMeter, 0.5f);
	settings.frames = maClamp(settings.frames, 2, 32);
	settings.slices = maClamp(settings.slices, 1, 32);
}

// returns true when a value is changed
static bool impostorSettingsWidgets(ImpostorBakeSettings& settings)
{
	bool changed = false;
	changed |= ImGui::InputFloat("Switch distance", &settings.distance, 10.0f, 50.0f, "%.0f");
	changed |= ImGui::SliderInt("Frames per side", &settings.frames, 2, 32);
	changed |= ImGui::Checkbox("Upper hemisphere only", &settings.hemi);
	changed |= ImGui::InputFloat("Texels per meter", &settings.texelsPerMeter, 1.0f, 4.0f, "%.1f");
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Atlas size is frames * model diameter * texels per meter, rounded up to 64");
	changed |= ImGui::SliderInt("Slices", &settings.slices, 1, 32);

	if (changed)
		impostorClampSettings(settings);
	return changed;
}

int CImpostorBaker::GetGroupCount()
{
	if (!m_groupsLoaded)
		LoadGroups();
	return m_groups.numElem();
}

const char* CImpostorBaker::GetGroupName(int groupIdx) const
{
	return m_groups.inRange(groupIdx) ? m_groups[groupIdx].name.ToCString() : "";
}

int CImpostorBaker::GetPathGroup(const EqString& path, bool* inherited)
{
	if (!m_groupsLoaded)
		LoadGroups();

	const EqString fixedPath = impostorFixPath(path);

	// a path line wins over directories, the closest directory over its parents
	int dirGroup = -1;
	int dirLength = 0;
	for (int i = 0; i < m_groups.numElem(); ++i)
	{
		for (const PathEntry& entry : m_groups[i].paths)
		{
			if (!entry.path.CompareCaseIns(fixedPath))
			{
				if (inherited)
					*inherited = false;
				return i;
			}

			const int entryLength = entry.path.Length();
			if (entryLength > dirLength && fixedPath.Length() > entryLength && fixedPath[entryLength] == '/'
				&& !fixedPath.Left(entryLength).CompareCaseIns(entry.path))
			{
				dirGroup = i;
				dirLength = entryLength;
			}
		}
	}

	if (inherited)
		*inherited = dirGroup != -1;
	return dirGroup;
}

void CImpostorBaker::SetPathsGroup(ArrayCRef<EqString> paths, int groupIdx)
{
	if (!m_groupsLoaded)
		LoadGroups();

	for (const EqString& path : paths)
	{
		const EqString fixedPath = impostorFixPath(path);
		if (!fixedPath.Length())
			continue;

		// a path is a line of one group
		for (Group& group : m_groups)
		{
			const int entryIdx = arrayFindIndexF(group.paths, [&](const PathEntry& entry) {
				return !entry.path.CompareCaseIns(fixedPath);
			});
			if (entryIdx != -1)
				group.paths.removeIndex(entryIdx);
		}

		if (!m_groups.inRange(groupIdx))
			continue;

		PathEntry& entry = m_groups[groupIdx].paths.append();
		entry.path = fixedPath;
		impostorCollectModels(fixedPath, entry.models);
	}

	SaveGroups();
}

void CImpostorBaker::GetModelSettings(const EqString& modelPath, ImpostorBakeSettings& settings)
{
	const int groupIdx = GetPathGroup(modelPath);
	if (groupIdx != -1)
		settings = m_groups[groupIdx].settings;
	else
		impostorGetDefaultSettings(settings);

	impostorClampSettings(settings);
}

EqString CImpostorBaker::MakeGroupName(const char* name, int ignoreIdx) const
{
	const EqString baseName = EqStringRef(name).TrimSpaces().Length() ? EqString(EqStringRef(name).TrimSpaces()) : EqString("group");

	EqString groupName = baseName;
	for (int n = 2; ; ++n)
	{
		const int foundIdx = arrayFindIndexF(m_groups, [&](const Group& group) {
			return !group.name.CompareCaseIns(groupName);
		});
		if (foundIdx == -1 || foundIdx == ignoreIdx)
			return groupName;

		groupName = EqString::Format("%s%d", baseName.ToCString(), n);
	}
}

void CImpostorBaker::LoadGroups()
{
	m_groups.clear();
	m_groupsLoaded = true;
	m_groupsChanged = false;

	KVSection kvs;
	if (!KV_LoadFromFile(s_impostorPathsFile, SP_MOD, kvs))
	{
		MsgWarning("%s is not found in the game directory\n", s_impostorPathsFile);
		m_currentGroup = -1;
		return;
	}

	// group <name> { <settings>; path <model or directory>; ... }
	for (const KVSection& groupSec : kvs.Keys("group"))
	{
		Group& group = m_groups.append();
		group.name = MakeGroupName(KV_GetValueString(&groupSec), m_groups.numElem() - 1);

		impostorGetDefaultSettings(group.settings);
		impostorReadSettings(groupSec, group.settings);
		impostorClampSettings(group.settings);

		for (const KVSection& pathSec : groupSec.Keys("path"))
		{
			const EqString path = impostorFixPath(KV_GetValueString(&pathSec));
			if (!path.Length())
				continue;

			PathEntry& entry = group.paths.append();
			entry.path = path;
			impostorCollectModels(path, entry.models);
		}
	}

	// -1 is the Defaults entry of the list
	m_currentGroup = maClamp(m_currentGroup, -1, m_groups.numElem() - 1);
}

void CImpostorBaker::SaveGroups()
{
	m_groupsChanged = false;

	KVSection kvs;
	for (const Group& group : m_groups)
	{
		KVSection& groupSec = kvs.CreateSection("group", group.name.ToCString());
		impostorWriteSettings(groupSec, group.settings);
		for (const PathEntry& entry : group.paths)
			groupSec.AddKey("path", entry.path.ToCString());
	}

	impostorSaveKV(kvs, s_impostorPathsFile);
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

	const float fluffyScale = impostorFluffyScale(material);

	KVSection shaderSec;
	shaderSec.SetName("ImpostorBake");
	if (baseTextureVar.IsValid())
		shaderSec.SetKey("BaseTexture", baseTextureVar.Get().ToCString());
	shaderSec.SetKey("AlphaTest", alphaTest);
	if (fluffyScale > 0.0f)
	{
		shaderSec.SetKey("FluffyTree", true);
		shaderSec.SetKey("FluffyScale", fluffyScale);

		const MatFloatProxy normalVar = material->FindMaterialVar("FluffyNormal");
		if (normalVar.IsValid())
			shaderSec.SetKey("FluffyNormal", normalVar.Get());

		const MatVec2Proxy lightVar = material->FindMaterialVar("FluffyLight");
		if (lightVar.IsValid())
		{
			const maVec2 fluffyLight = lightVar.Get();
			shaderSec.SetKey("FluffyLight", EqString::Format("[%g %g]", fluffyLight.x, fluffyLight.y).ToCString());
		}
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

	GetModelSettings(modelPath, m_bakeSettings);

	// loads the model materials, fluffy leaf quads are moved by up to FluffyScale along both frame axes
	float fluffyExtent = 0.0f;
	m_bakeShadow = 1.0f;
	for (const IMaterialPtr& material : geom->GetMaterials(0))
	{
		GetBakeMaterial(material)->WaitForLoading();

		const float fluffyScale = impostorFluffyScale(material);
		if (fluffyScale <= 0.0f)
			continue;
		fluffyExtent = maMax(fluffyExtent, fluffyScale * maSqrt(2.0f));

		// the leaves are most of the impostor, without the key they don't shade each other (Skinned shader default)
		const MatFloatProxy shadowVar = material->FindMaterialVar("FluffyShadow");
		m_bakeShadow = maMin(m_bakeShadow, shadowVar.IsValid() ? shadowVar.Get() : 0.0f);
	}

	const maBox& bbox = geom->GetBoundingBox();
	const float radius = maMax(maLength(bbox.GetSize()) * 0.5f + fluffyExtent, 0.01f);
	m_bakeSphere = maVec4(bbox.GetCenter(), radius);

	// frame cell covers the diameter; readback of the WebGPU renderer copies rows aligned to 256 bytes
	const int maxAtlasSize = egfman_impMaxAtlasSize.GetInt() & ~63;
	const int wantedAtlasSize = static_cast<int>(maCeil(radius * 2.0f * m_bakeSettings.texelsPerMeter * m_bakeSettings.frames));
	m_bakeAtlasSize = maClamp((wantedAtlasSize + 63) & ~63, 64, maMax(maxAtlasSize, 64));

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
		.ColorTarget(m_albedoTarget, true, maColor(0.0f, 0.0f, 0.0f, 0.0f))
		.ColorTarget(m_normalTarget, true, maColor(0.5f, 0.5f, 1.0f, 0.5f))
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
	const maVec3 center = m_bakeSphere.xyz();

	// depth range 0..1 covers the bounding sphere, the frame plane is at 0.5
	const maMat4 projMat = maOrthoMatrixR(-radius, radius, -radius, radius, radius, radius * 3.0f);
	g_matSystem->SetMatrix(MATRIXMODE_PROJECTION, projMat);
	g_matSystem->SetMatrix(MATRIXMODE_WORLD, identity4);

	for (int fy = 0; fy < frames; ++fy)
	{
		for (int fx = 0; fx < frames; ++fx)
		{
			const maVec3 dir = impostorGridToDir(maVec2(fx, fy) / static_cast<float>(frames - 1), m_bakeSettings.hemi);
			maVec3 right, up;
			impostorFrameBasis(dir, right, up);

			const maVec3 look = -dir;
			const maVec3 eye = center + dir * radius * 2.0f;
			const maMat4 viewMat(
				maVec4(right, -maDot(right, eye)),
				maVec4(up, -maDot(up, eye)),
				maVec4(look, -maDot(look, eye)),
				maVec4(0.0f, 0.0f, 0.0f, 1.0f));
			g_matSystem->SetMatrix(MATRIXMODE_VIEW, viewMat);

			rendPass->SetViewport(maRect(fx * cellSize, fy * cellSize, (fx + 1) * cellSize, (fy + 1) * cellSize), 0.0f, 1.0f);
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
	if (!impostorReadbackTarget(m_albedoTarget, albedo) || !impostorReadbackTarget(m_normalTarget, normal))
	{
		MsgError("Impostor: can't read back atlas of %s\n", modelPath.ToCString());
		return false;
	}

	const ImpostorBakeSettings& settings = m_bakeSettings;

	CImage slices;
	impostorMakeSlices(albedo, settings.frames, settings.slices, slices);
	impostorDilate(albedo, normal, settings.frames);

	const EqString materialName = impostorMaterialName(modelPath);
	const EqString srcPath = fnmPathCombine(s_impostorMaterialsDir, materialName);

	bool saved = impostorSaveImage(albedo, srcPath + "_albedo.tga");
	saved = impostorSaveImage(normal, srcPath + "_normal.tga") && saved;
	saved = impostorSaveImage(slices, srcPath + "_slices.tga") && saved;

	{
		KVSection matKvs;
		KVSection& shaderSec = matKvs.CreateSection("Impostor");
		impostorAddTexture(shaderSec, "BaseTexture", materialName + "_albedo", "diffuse_alphatest");
		impostorAddTexture(shaderSec, "NormalTexture", materialName + "_normal", "impostor_normal");
		impostorAddTexture(shaderSec, "SliceTexture", materialName + "_slices", "gradients");
		// material vars take only the first value, vectors are strings
		shaderSec.SetKey("ImpostorCenter", EqString::Format("[%g %g %g]", m_bakeSphere.x, m_bakeSphere.y, m_bakeSphere.z).ToCString());
		shaderSec.SetKey("ImpostorRadius", m_bakeSphere.w);
		shaderSec.SetKey("ImpostorFrames", settings.frames);
		shaderSec.SetKey("ImpostorHemi", settings.hemi);
		shaderSec.SetKey("ImpostorSlices", settings.slices);
		if (m_bakeShadow < 1.0f)
			shaderSec.SetKey("ImpostorShadow", m_bakeShadow);
		shaderSec.SetKey("Address", "clamp");
		// shadows are drawn by the game ImpostorShadowBuild shader
		saved = impostorSaveKV(matKvs, srcPath + ".mat") && saved;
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
		saved = impostorSaveKV(impKvs, EqString(fnmPathApplyExt(modelPath, s_egfImpostorExt))) && saved;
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

	EqString cmdLine(EqString::Format("texcooker.exe -target %s -materialList \"%s\"", egfman_impTexCookerTarget.GetString(), listFileName.ToCString()));

	// the materials are baked into the game or dev addon directory of this process
	for (const char* pathArg : { "-game", "-devAddon" })
	{
		// quoted when it has spaces
		const char* path = g_cmdLine->GetArgumentsOf(g_cmdLine->Find(pathArg));
		if (path && *path)
			cmdLine.Append(EqString::Format(" %s %s", pathArg, path));
	}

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

		// the scope is popped on this thread when the queue is finished
		if (!m_sourceControlScope)
		{
			m_sourceControlScope = true;
			g_fileSystem->PushSourceControlChangelist(s_impostorChangelistDesc);
		}

		if (!m_outputsPrepared)
			PrepareOutputFiles();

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

	// adds the new files and reverts the unchanged ones
	FinishSourceControl();

	if (m_bakedMaterials.numElem() && egfman_impTexCooker.GetBool())
		RunTexCooker();

	m_bakeFinished = m_bakedMaterials.numElem() > 0;
	m_bakedMaterials.clear();
}

void CImpostorBaker::DrawWindow(bool& open, const char* currentModel)
{
	if (!m_groupsLoaded)
		LoadGroups();

	ImGui::SetNextWindowSize(ImGuiScaled(1000, 560), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Impostor baker", &open))
	{
		ImGui::End();
		return;
	}

	ImGui::BeginDisabled(IsBaking());

	// groups | settings of the selected group | its paths.
	// Child windows of the columns fill this child: in a table without scrolling they would take
	// the rest of the window and push the bake buttons out
	const float footerHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y + 1.0f;	// separator and the buttons
	ImGui::BeginChild("##impostorColumns", ImVec2(0.0f, -footerHeight));
	constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV;
	if (ImGui::BeginTable("##impostorLayout", 3, tableFlags))
	{
		ImGui::TableSetupColumn("Groups", ImGuiTableColumnFlags_WidthStretch, 0.25f);
		ImGui::TableSetupColumn("Settings", ImGuiTableColumnFlags_WidthStretch, 0.35f);
		ImGui::TableSetupColumn("Models", ImGuiTableColumnFlags_WidthStretch, 0.4f);
		ImGui::TableNextRow();

		ImGui::TableSetColumnIndex(0);
		DrawGroups();

		ImGui::TableSetColumnIndex(1);
		DrawSettings();

		ImGui::TableSetColumnIndex(2);
		if (m_groups.inRange(m_currentGroup))
			DrawGroupPaths(m_groups[m_currentGroup]);
		else
			ImGui::TextDisabled("Models out of the groups use the default settings");

		ImGui::EndTable();
	}
	ImGui::EndChild();

	ImGui::Separator();

	ImGui::BeginDisabled(!m_groups.numElem());
	if (ImGui::Button("Bake all"))
	{
		for (const Group& group : m_groups)
		{
			for (const PathEntry& entry : group.paths)
				QueuePaths(entry.models);
		}
	}
	ImGui::EndDisabled();

	const bool anyGroupChecked = arrayFindIndexF(m_groups, [](const Group& group) { return group.bake; }) != -1;
	ImGui::SameLine();
	ImGui::BeginDisabled(!anyGroupChecked);
	if (ImGui::Button("Bake selected groups"))
	{
		for (const Group& group : m_groups)
		{
			if (!group.bake)
				continue;
			for (const PathEntry& entry : group.paths)
				QueuePaths(entry.models);
		}
	}
	ImGui::EndDisabled();

	ImGui::SameLine();
	ImGui::BeginDisabled(!currentModel);
	if (ImGui::Button("Bake current model"))
	{
		const EqString modelPath(currentModel);
		QueuePaths(ArrayCRef<EqString>(&modelPath, 1));
	}
	ImGui::EndDisabled();

	ImGui::EndDisabled();

	// the file is not written on every step of a drag
	if (m_groupsChanged && !ImGui::IsAnyItemActive())
		SaveGroups();

	if (IsBaking())
	{
		ImGui::SameLine();
		if (m_loadingModels || m_loadingMaterials)
			ImGui::Text("Loading %d models, %d materials", m_loadingModels, m_loadingMaterials);
		else
			ImGui::Text("Baking %s, %d left", m_queue[0].ToCString(), m_queue.numElem());
	}

	ImGui::End();
}

void CImpostorBaker::DrawGroups()
{
	ImGui::TextUnformatted(s_impostorPathsFile);
	ImGui::SameLine();
	if (ImGui::SmallButton("Reload"))
		LoadGroups();

	if (ImGui::SmallButton("Add"))
	{
		m_nameGroup = -1;
		m_groupName[0] = 0;
		ImGui::OpenPopup("##groupName");
	}

	ImGui::BeginDisabled(!m_groups.inRange(m_currentGroup));
	ImGui::SameLine();
	if (ImGui::SmallButton("Rename"))
	{
		m_nameGroup = m_currentGroup;
		strncpy(m_groupName, m_groups[m_currentGroup].name.ToCString(), sizeof(m_groupName) - 1);
		m_groupName[sizeof(m_groupName) - 1] = 0;
		ImGui::OpenPopup("##groupName");
	}
	ImGui::SameLine();
	if (ImGui::SmallButton("Remove"))
		ImGui::OpenPopup("##groupRemove");
	ImGui::EndDisabled();

	// the checkbox selects the group for Bake selected groups, the name shows its settings and paths.
	// Defaults are the settings of models out of the groups, they have no paths and are not baked
	if (ImGui::BeginChild("##impostorGroups", ImVec2(0, 0), true))
	{
		ImGui::Dummy(ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight()));
		ImGui::SameLine();
		if (ImGui::Selectable("(defaults)", m_currentGroup == -1))
			m_currentGroup = -1;
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Settings of models out of the groups and of new groups");

		for (int i = 0; i < m_groups.numElem(); ++i)
		{
			Group& group = m_groups[i];
			int numModels = 0;
			for (const PathEntry& entry : group.paths)
				numModels += entry.models.numElem();

			ImGui::PushID(i);
			ImGui::Checkbox("##bake", &group.bake);
			ImGui::SameLine();
			if (ImGui::Selectable(group.name.ToCString(), i == m_currentGroup))
				m_currentGroup = i;
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%d paths, %d models", group.paths.numElem(), numModels);
			ImGui::PopID();
		}
	}
	ImGui::EndChild();

	// popups are opened by the buttons above, in the same id scope
	DrawGroupPopups();
}

void CImpostorBaker::DrawSettings()
{
	if (!ImGui::BeginChild("##impostorSettings", ImVec2(0, 0), false))
	{
		ImGui::EndChild();
		return;
	}

	ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);

	if (m_groups.inRange(m_currentGroup))
	{
		Group& group = m_groups[m_currentGroup];
		ImGui::Text("Group '%s'", group.name.ToCString());

		ImGui::PushID("group");
		m_groupsChanged |= impostorSettingsWidgets(group.settings);
		ImGui::PopID();
	}
	else
	{
		// archived ConVars (cfg/egfman2.cfg)
		ImGui::TextUnformatted("Defaults (models out of groups, new groups)");

		ImGui::PushID("defaults");
		ImpostorBakeSettings defaults;
		impostorGetDefaultSettings(defaults);
		if (impostorSettingsWidgets(defaults))
			impostorSetDefaultSettings(defaults);
		ImGui::PopID();
	}

	ImGui::Separator();

	int maxSizeIdx = 0;
	for (int i = 0; i < elementsOf(s_impostorMaxAtlasSizes); ++i)
	{
		if (s_impostorMaxAtlasSizes[i] <= egfman_impMaxAtlasSize.GetInt())
			maxSizeIdx = i;
	}
	if (ImGui::Combo("Max atlas size", &maxSizeIdx, "1024\0" "2048\0" "4096\0" "8192\0"))
		egfman_impMaxAtlasSize.SetInt(s_impostorMaxAtlasSizes[maxSizeIdx]);

	bool runTexCooker = egfman_impTexCooker.GetBool();
	if (ImGui::Checkbox("Run TexCooker", &runTexCooker))
		egfman_impTexCooker.SetBool(runTexCooker);

	char texCookerTarget[32]{};
	strncpy(texCookerTarget, egfman_impTexCookerTarget.GetString(), sizeof(texCookerTarget) - 1);
	if (ImGui::InputText("TexCooker target", texCookerTarget, sizeof(texCookerTarget)))
		egfman_impTexCookerTarget.SetValue(texCookerTarget);

	ImGui::PopItemWidth();
	ImGui::EndChild();
}

void CImpostorBaker::DrawGroupPaths(Group& group)
{
	// Move selection also moves the selected entries hidden by the filter
	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##impostorPathsFilter", "Filter", m_pathsFilter, sizeof(m_pathsFilter));

	if (ImGui::BeginChild("##impostorPaths", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), true))
	{
		for (PathEntry& entry : group.paths)
		{
			if (m_pathsFilter[0] && entry.path.Find(m_pathsFilter) == -1)
				continue;

			ImGui::PushID(&entry);
			ImGui::Checkbox(entry.path.ToCString(), &entry.selected);
			ImGui::SameLine();
			ImGui::TextDisabled("(%d models)", entry.models.numElem());
			ImGui::PopID();
		}
	}
	ImGui::EndChild();

	Array<EqString> selection(PP_SL);
	for (const PathEntry& entry : group.paths)
	{
		if (entry.selected)
			selection.append(entry.path);
	}

	ImGui::BeginDisabled(!selection.numElem());
	if (ImGui::Button("Move selection ->"))
		ImGui::OpenPopup("##movePaths");
	ImGui::SameLine();
	if (ImGui::Button("Bake selection"))
	{
		for (const PathEntry& entry : group.paths)
		{
			if (entry.selected)
				QueuePaths(entry.models);
		}
	}
	ImGui::EndDisabled();

	if (!ImGui::BeginPopup("##movePaths"))
		return;

	// group paths change after the move, the popup is closed by the menu item
	int targetGroup = -2;
	for (int i = 0; i < m_groups.numElem(); ++i)
	{
		if (i == m_currentGroup)
			continue;
		if (ImGui::MenuItem(m_groups[i].name.ToCString()))
			targetGroup = i;
	}
	if (m_groups.numElem() > 1)
		ImGui::Separator();
	if (ImGui::MenuItem("Remove from ImpostorPaths.cfg"))
		targetGroup = -1;
	ImGui::EndPopup();

	if (targetGroup != -2)
		SetPathsGroup(selection, targetGroup);
}

void CImpostorBaker::DrawGroupPopups()
{
	if (ImGui::BeginPopup("##groupName"))
	{
		ImGui::TextUnformatted(m_nameGroup == -1 ? "New group" : "Rename group");
		if (ImGui::IsWindowAppearing())
			ImGui::SetKeyboardFocusHere();

		const bool entered = ImGui::InputText("##name", m_groupName, sizeof(m_groupName), ImGuiInputTextFlags_EnterReturnsTrue);
		if (ImGui::Button("OK") || entered)
		{
			const EqString groupName = MakeGroupName(m_groupName, m_nameGroup);
			if (m_groups.inRange(m_nameGroup))
			{
				m_groups[m_nameGroup].name = groupName;
			}
			else
			{
				Group& group = m_groups.append();
				group.name = groupName;
				impostorGetDefaultSettings(group.settings);
				impostorClampSettings(group.settings);
				m_currentGroup = m_groups.numElem() - 1;
			}

			SaveGroups();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	if (ImGui::BeginPopup("##groupRemove"))
	{
		if (m_groups.inRange(m_currentGroup))
		{
			const Group& group = m_groups[m_currentGroup];
			ImGui::Text("Remove group '%s' and its %d paths?", group.name.ToCString(), group.paths.numElem());
			if (ImGui::Button("Remove"))
			{
				m_groups.removeIndex(m_currentGroup);
				m_currentGroup = m_groups.numElem() ? maMin(m_currentGroup, m_groups.numElem() - 1) : -1;
				SaveGroups();
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
		}
		if (ImGui::Button("Cancel"))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}
