//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Studio Geometry Form
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ConVar.h"
#include "core/IFileSystem.h"
#include "core/platform/eqjobmanager.h"
#include "utils/KeyValues.h"
#include "math/Utility.h"

#include "studiofile/StudioLoader.h"
#include "StudioGeom.h"
#include "StudioCache.h"

#include "physics/IStudioShapeCache.h"
#include "render/Decals.h"
#include "render/StudioRenderDefs.h"
#include "materialsystem1/IMaterialSystem.h"

using namespace Threading;

DECLARE_CVAR_CLAMP(r_egf_LodTest, "-1", -1.0f, MAX_MODEL_LODS, "Studio LOD test", CV_CHEAT);
DECLARE_CVAR(r_egf_NoTempDecals, "0", "Disables temp decals", CV_CHEAT);
DECLARE_CVAR(r_egf_LodScale, "1.0", "Studio model LOD scale", CV_ARCHIVE);
DECLARE_CVAR_CLAMP(r_egf_LodStart, "0", 0, MAX_MODEL_LODS, "Studio LOD start index", CV_ARCHIVE);
DECLARE_CVAR(r_force_softwareskinning, "0", "Force software skinning", CV_UNREGISTERED);
DECLARE_CVAR(r_egf_impostors, "1", "Draw octahedral impostors of the models as the last LOD", CV_ARCHIVE);

static constexpr int s_maxImpostorSlices = 32;
static constexpr int s_impostorSliceVerts = 4;
static constexpr int s_impostorSliceIndices = 6;


// Software vertex transformation, only for compatibility
static bool TransformEGFVertex(EGFHwVertex::PositionUV& vertPos, EGFHwVertex::TBN& tbn, EGFHwVertex::BoneWeights& vertWeight, Matrix4x4* pMatrices)
{
	bool bAffected = false;

	Vector3D pos = vec3_zero;
	Vector3D normal = vec3_zero;
	Vector3D tangent = vec3_zero;
	Vector3D binormal = vec3_zero;

	for (int i = 0; i < MAX_MODEL_VERTEX_WEIGHTS; ++i)
	{
		const int boneIdx = vertWeight.boneIndices[i];
		if (boneIdx == -1)
			continue;

		const float weight = vertWeight.boneWeights[i];
		pos += transformPoint(Vector3D(vertPos.pos.xyz()), pMatrices[boneIdx]) * weight;

		normal += rotateVector(Vector3D(tbn.normal), pMatrices[boneIdx]) * weight;
		tangent += rotateVector(Vector3D(tbn.tangent), pMatrices[boneIdx]) * weight;
		binormal += rotateVector(Vector3D(tbn.binormal), pMatrices[boneIdx]) * weight;

		bAffected = true;
	}

	if (bAffected)
	{
		vertPos.pos = Vector4D(pos, 1.0f);

		tbn.normal = normal;
		tbn.tangent = tangent;
		tbn.binormal = binormal;
	}

	return bAffected;
}

static int s_studioInstanceFormatId = 0;
void CEqStudioGeom::SetInstanceFormatId(int instanceFormatId)
{
	s_studioInstanceFormatId = instanceFormatId;
}

CEqStudioGeom::CEqStudioGeom()
	: m_cacheIdx(STUDIOCACHE_INVALID_IDX)
{
}

CEqStudioGeom::~CEqStudioGeom()
{
	EGF_LOADING_CRITICAL_SECTION(this);
	DestroyModel();
}

int CEqStudioGeom::ConvertBoneMatricesToQuaternions(const Matrix4x4* boneMatrices, RenderBoneTransform* bquats) const
{
	const studioHdr_t& studio = GetStudioHdr();
	const int numBones = studio.numBones;

	ASSERT(!fisNan(boneMatrices[0].rows[0].x));

	for (int i = 0; i < numBones; i++)
	{
		const Matrix4x4 transform = m_joints[i].invAbsTrans * boneMatrices[i];

		// cast matrices to quaternions
		// note that quaternions uses transposes matrix set.
		bquats[i].quat = Quaternion(transform.getRotationComponentTransposed());
		// the shader rotates by the quaternion as it is: a non-unit one (the matrix is never exactly
		// orthonormal in floats) scales the vertices
		bquats[i].quat.normalize();
		bquats[i].origin = Vector4D(transform.getTranslationComponent(), 1);
	}

	return numBones;
}

#if 0
//------------------------------------------
// Software skinning of model. Very slow, but recomputes bounding box for all model
// Mobile GPUs could benefit from that at some point
//------------------------------------------
bool CEqStudioGeom::PrepareForSkinning(Matrix4x4* jointMatrices) const
{
	const studiohdr_t* studio = m_studio;

	if (!jointMatrices)
		return false;

	if (!studio)
		return false;

	if (studio->numBones == 0)
		return false; // model is not animatable, skip

	if (!r_force_softwareskinning.GetBool())
	{

		if (m_skinningDirty)
		{
			m_vertexBuffer->Update(m_softwareVerts, m_vertexBuffer->GetVertexCount() * sizeof(EGFHwVertex));
			m_skinningDirty = false;
		}

		RenderBoneTransform rendBoneTransforms[128];
		const int numBones = ComputeQuaternionsForSkinning(this, drawProperties.boneTransforms, rendBoneTransforms);
		g_matSystem->SetSkinningBones(ArrayCRef(rendBoneTransforms, numBones));

		return true;
	}
	else if (m_forceSoftwareSkinning && r_force_softwareskinning.GetBool())
	{
		m_skinningDirty = true;

		// multiply since jointMatrices are relative to bones
		Matrix4x4 tempMatrixArray[128];
		for (int i = 0; i < studio->numBones; i++)
			tempMatrixArray[i] = (!m_joints[i].absTrans * jointMatrices[i]);

		const int verticesCount = m_vertexBuffer->GetVertexCount();
		EGFHwVertex* bufferData = nullptr;
		if (m_vertexBuffer->Lock(0, verticesCount, (void**)&bufferData, BUFFERFLAG_WRITE))
		{
			// setup each bone's transformation
			for (int i = 0; i < verticesCount; i++)
			{
				EGFHwVertex vert = m_softwareVerts[i];
				TransformEGFVertex(vert, tempMatrixArray);

				bufferData[i] = vert;
			}

			m_vertexBuffer->Unlock();
			return false;
		}
	}

	return false;
}
#endif

void CEqStudioGeom::DestroyModel()
{
	DevMsg(DEVMSG_CORE, "DestroyModel: '%s'\n", m_name.ToCString());

	Atomic::Exchange(m_readyState, MODEL_LOAD_ERROR);

	for (int i = 0; i < EGFHwVertex::VERT_COUNT; ++i)
		m_vertexBuffers[i] = nullptr;
	m_indexBuffer = nullptr;

	m_motionData.clear();
	m_materials.clear(true);
	m_impostor = {};
	m_skinNames.clear(true);
	m_materialCount = 0;
	m_boundingBox.Reset();

	g_studioShapeCache->DestroyStudioCache(m_physModel);
	Studio_FreePhysModel(m_physModel);
	m_physModel = {};

	if (m_studio)
		Studio_FreeModel(m_studio);
	m_studio = nullptr;

	for (HWGeomRef& geomRef : m_hwGeomRefs)
		PPDeleteArrayRef(geomRef.meshRefs);
	PPDeleteArrayRef(m_hwGeomRefs);

	SAFE_DELETE_ARRAY(m_joints);
}

void CEqStudioGeom::LoadPhysicsData()
{
	const EqString physDataFilename = fnmPathApplyExt(m_name, s_egfPhysicsObjectExt);

	if (!Studio_LoadPhysModel(physDataFilename, m_physModel))
		return;

	DevMsg(DEVMSG_CORE, "Loaded physics object data '%s'\n", physDataFilename.ToCString());
	g_studioShapeCache->InitStudioCache(m_physModel);
}

static int CopyGroupVertexDataToHWList(EGFHwVertex::PositionUV* hwVertPosList, EGFHwVertex::TBN* hwVertTbnList, EGFHwVertex::BoneWeights* hwVertWeightList, EGFHwVertex::Color* hwVertColorList, int currentVertexCount, const studioMeshDesc_t* pMesh, BoundingBox& aabb)
{
	for (int32 i = 0; i < pMesh->numVertices; i++)
	{
		if(hwVertPosList)
		{
			if (pMesh->vertexType & STUDIO_VERTFLAG_POS_UV)
			{
				const studioVertexPosUv_t* vertPosUv = pMesh->pPosUvs(i);
				hwVertPosList[currentVertexCount] = EGFHwVertex::PositionUV(*vertPosUv);
				aabb.AddVertex(vertPosUv->point);
			}
		}
		if(hwVertTbnList)
		{
			if (pMesh->vertexType & STUDIO_VERTFLAG_TBN)
				hwVertTbnList[currentVertexCount] = EGFHwVertex::TBN(*pMesh->pTBNs(i));
		}
		if(hwVertWeightList)
		{
			if (pMesh->vertexType & STUDIO_VERTFLAG_BONEWEIGHT)
				hwVertWeightList[currentVertexCount] = EGFHwVertex::BoneWeights(*pMesh->pBoneWeight(i));
			else
				hwVertWeightList[currentVertexCount].boneIndices[0] = -1;
		}
		if (hwVertColorList)
		{
			if (pMesh->vertexType & STUDIO_VERTFLAG_COLOR)
				hwVertColorList[currentVertexCount] = EGFHwVertex::Color(*pMesh->pColor(i));
			else
				hwVertColorList[currentVertexCount].color = color_white.pack();
		}
		++currentVertexCount;
	}

	return pMesh->numVertices;
}

static int CopyGroupIndexDataToHWList(void* indexData, int indexSize, int currentIndexCount, const studioMeshDesc_t* pMesh, int vertex_add_offset)
{
	if (indexSize == sizeof(int))
	{
		uint32* indices = (uint32*)indexData;
		for (uint32 i = 0; i < pMesh->numIndices; i++)
		{
			const uint32 index = (*pMesh->pVertexIdx(i)) + vertex_add_offset;
			indices[currentIndexCount++] = index;
		}
	}
	else if (indexSize == sizeof(short))
	{
		uint16* indices = (uint16*)indexData;
		for (uint32 i = 0; i < pMesh->numIndices; i++)
		{
			const uint32 index = (*pMesh->pVertexIdx(i)) + vertex_add_offset;
			indices[currentIndexCount++] = index & 0xffff;
		}
	}
	else
	{
		ASSERT_FAIL("CopyGroupIndexDataToHWList - Bad index size");
	}

	return pMesh->numIndices;
}

bool CEqStudioGeom::LoadModel(const char* pszPath, bool useJob)
{
	m_name = pszPath;
	fnmPathFixSeparators(m_name);

	// first we switch to loading
	Atomic::Exchange(m_readyState, MODEL_LOAD_IN_PROGRESS);

	if (useJob)
	{
		// the rest of the file is read by the job
		if (!Studio_CheckModel(m_name))
		{
			DestroyModel();
			return false;
		}

		Promise<bool> loadingPromise;
		m_loadingFuture = loadingPromise.CreateFuture();

		// jobs after it check m_studio in case if the file could not be read
		FunctionJob* readFileJob = PPNew FunctionJob("ReadEGF", [this](void*, int) {
			LoadFromFile();
		});
		readFileJob->DeleteOnFinish();
		readFileJob->InitJob();

		FunctionJob* loadModelJob = PPNew FunctionJob("LoadEGF", [this](void*, int) {
			if (!m_studio)
				return;

			LoadMaterials();
			LoadPhysicsData();
			LoadSetupBones();
		});
		loadModelJob->DeleteOnFinish();
		loadModelJob->InitJob();
		loadModelJob->AddWait(readFileJob);

		FunctionJob* loadGeomJob = PPNew FunctionJob("LoadEGFHWGeom", [this](void*, int) {
			DevMsg(DEVMSG_CORE, "Loading HW geom for %s, state: %d\n", GetName(), m_readyState);

			if (m_studio)
				LoadGenerateVertexBuffer();
		});
		loadGeomJob->DeleteOnFinish();
		loadGeomJob->InitJob();
		loadGeomJob->AddWait(readFileJob);

		FunctionJob* loadMotionsJob = PPNew FunctionJob("LoadStudioMotion", [this](void*, int) {
			if (!m_studio)
				return;
			DevMsg(DEVMSG_CORE, "Loading motions for %s, state: %d\n", GetName(), m_readyState);

			LoadMotionPackages();
		});
		loadMotionsJob->DeleteOnFinish();
		loadMotionsJob->InitJob();
		loadMotionsJob->AddWait(loadModelJob);

		FunctionJob* finishJob = PPNew FunctionJob("FinishSyncJob", [this, loadingPromise](void*, int) {
			const EModelLoadingState newState = m_studio ? MODEL_LOAD_OK : MODEL_LOAD_ERROR;
			DevMsg(DEVMSG_CORE, "Finished loading %s, state: %d\n", GetName(), newState);

			// the model can be deleted since the state is changed, don't access it after
			Atomic::Exchange(m_readyState, newState);
			loadingPromise.SetResult(newState == MODEL_LOAD_OK);
		});
		finishJob->DeleteOnFinish();
		finishJob->InitJob();
		finishJob->AddWait(loadModelJob);
		finishJob->AddWait(loadGeomJob);
		finishJob->AddWait(loadMotionsJob);

		CEqJobManager& jobMng = *g_studioCache->GetJobMng();
		jobMng.StartJob(finishJob);
		jobMng.StartJob(loadMotionsJob);
		jobMng.StartJob(loadGeomJob);
		jobMng.StartJob(loadModelJob);
		jobMng.StartJob(readFileJob);

		return true;
	}

	// single-thread version
	if (!LoadFromFile())
	{
		DestroyModel();
		return false;
	}

	LoadMaterials();
	LoadGenerateVertexBuffer();
	LoadSetupBones();
	LoadMotionPackages();
	LoadPhysicsData();
	
	Atomic::Exchange(m_readyState, MODEL_LOAD_OK);

	return true;
}

bool CEqStudioGeom::LoadFromFile()
{
	studioHdr_t* pHdr = Studio_LoadModel(m_name);

	if (!pHdr)
		return false; // get out, nothing to load

	// GetStudioHdr of other threads waits for it
	Atomic::Exchange(m_studio, pHdr);

	// before other jobs: the geometry job needs the slice count, the material is loaded with the model ones
	LoadImpostorDesc();

	return true;
}

void CEqStudioGeom::LoadImpostorDesc()
{
	KVSection kvs;
	if (!KV_LoadFromFile(fnmPathApplyExt(m_name, s_egfImpostorExt), SP_MOD, kvs))
		return;

	if (m_studio->numLodParams >= MAX_MODEL_LODS)
	{
		MsgWarning("Model '%s' has %d LODs, no room for impostor\n", m_name.ToCString(), m_studio->numLodParams);
		return;
	}

	EqStringRef materialName;
	if (const KVSection* materialSec = kvs.FindSection("material"))
		materialSec->GetValues(materialName);

	if (!materialName.Length())
	{
		MsgError("Impostor of '%s' has no material\n", m_name.ToCString());
		return;
	}

	int slices = 1;
	if (const KVSection* distanceSec = kvs.FindSection("distance"))
		distanceSec->GetValues(m_impostor.distance);
	if (const KVSection* slicesSec = kvs.FindSection("slices"))
		slicesSec->GetValues(slices);

	m_impostor.slices = clamp(slices, 1, s_maxImpostorSlices);
	m_impostor.material = g_matSystem->GetMaterial(materialName.ToCString(), s_studioInstanceFormatId);
}

void CEqStudioGeom::LoadGenerateVertexBuffer()
{
	const studioHdr_t* studio = m_studio;

	// use index size
	int numVertices = 0;
	int numIndices = 0;

	int allVertexFeatureFlags = 0;

	// find vert and index count
	for (int i = 0; i < studio->numMeshGroups; i++)
	{
		const studioMeshGroupDesc_t* pMeshGroupDesc = studio->pMeshGroupDesc(i);
		for (int j = 0; j < pMeshGroupDesc->numMeshes; j++)
		{
			const studioMeshDesc_t* pMesh = pMeshGroupDesc->pMesh(j);
			numVertices += pMesh->numVertices;
			numIndices += pMesh->numIndices;

			allVertexFeatureFlags |= pMesh->vertexType;
		}
	}

	// impostor quads are made from the index values, so vertex fetch of the model streams must stay in range
	const int numImpostorIndices = m_impostor.material ? m_impostor.slices * s_impostorSliceIndices : 0;
	if (numImpostorIndices && numVertices < m_impostor.slices * s_impostorSliceVerts)
	{
		MsgWarning("Model '%s' has %d vertices, impostor with %d slices needs %d\n", m_name.ToCString(), numVertices, m_impostor.slices, m_impostor.slices * s_impostorSliceVerts);
		m_impostor = {};
	}

	const int indexSize = numVertices > int(USHRT_MAX) ? sizeof(int) : sizeof(short);

	// FIXME: separate per each mesh since each mesh has different features?
	EGFHwVertex::PositionUV* allPositionUvsList = nullptr;
	EGFHwVertex::TBN* allTbnList = nullptr;
	EGFHwVertex::BoneWeights* allBoneWeightsList = nullptr;
	EGFHwVertex::Color* allColorList = nullptr;

	if(allVertexFeatureFlags & STUDIO_VERTFLAG_POS_UV)
		allPositionUvsList = PPNew EGFHwVertex::PositionUV[numVertices];

	if (allVertexFeatureFlags & STUDIO_VERTFLAG_TBN)
		allTbnList = PPNew EGFHwVertex::TBN[numVertices];

	if (allVertexFeatureFlags & STUDIO_VERTFLAG_BONEWEIGHT)
		allBoneWeightsList = PPNew EGFHwVertex::BoneWeights[numVertices];

	if (allVertexFeatureFlags & STUDIO_VERTFLAG_COLOR)
		allColorList = PPNew EGFHwVertex::Color[numVertices];

	ubyte* allIndices = PPNew ubyte[indexSize * (numIndices + numImpostorIndices) + 4];

	numVertices = 0;
	numIndices = 0;

	static const EPrimTopology s_egfPrimTypeMap[] = {
		PRIM_TRIANGLES, 
		PRIM_TRIANGLE_STRIP, // was fan, now placeholder
		PRIM_TRIANGLE_STRIP,
	};

	m_hwGeomRefs = PPNewArrayRef(HWGeomRef, studio->numMeshGroups);
	for (int i = 0; i < studio->numMeshGroups; i++)
	{
		const studioMeshGroupDesc_t* pMeshGroupDesc = studio->pMeshGroupDesc(i);
		ArrayRef<HWGeomRef::MeshRef> meshRefs = PPNewArrayRef(HWGeomRef::MeshRef, pMeshGroupDesc->numMeshes);
		
		for (int j = 0; j < pMeshGroupDesc->numMeshes; j++)
		{
			// add vertices, add indices
			const studioMeshDesc_t* pMeshDesc = pMeshGroupDesc->pMesh(j);
			HWGeomRef::MeshRef& meshRef = meshRefs[j];

			meshRef.firstIndex = numIndices;
			meshRef.indexCount = pMeshDesc->numIndices;
			meshRef.primType = s_egfPrimTypeMap[pMeshDesc->primitiveType];
			meshRef.materialIdx = pMeshDesc->materialIndex;
			meshRef.supportsSkinning = (pMeshDesc->vertexType & STUDIO_VERTFLAG_BONEWEIGHT);

			const int newOffset = numVertices;

			numVertices += CopyGroupVertexDataToHWList(
				allPositionUvsList,
				allTbnList, 
				allBoneWeightsList,
				allColorList,
				numVertices, 
				pMeshDesc, m_boundingBox);
			numIndices += CopyGroupIndexDataToHWList(allIndices, indexSize, numIndices, pMeshDesc, newOffset);
		}

		m_hwGeomRefs[i].meshRefs = meshRefs;
	}

	if (m_impostor.material)
	{
		// two triangles per slice, corners (0,0) (1,0) (0,1) (1,1) of the slice in the vertex id
		static const int s_sliceIndices[s_impostorSliceIndices] = { 0, 1, 2, 2, 1, 3 };

		m_impostor.firstIndex = numIndices;
		m_impostor.indexCount = m_impostor.slices * s_impostorSliceIndices;
		for (int i = 0; i < m_impostor.slices; ++i)
		{
			for (int j = 0; j < s_impostorSliceIndices; ++j)
			{
				const int index = i * s_impostorSliceVerts + s_sliceIndices[j];
				if (indexSize == sizeof(int))
					reinterpret_cast<uint32*>(allIndices)[numIndices++] = index;
				else
					reinterpret_cast<uint16*>(allIndices)[numIndices++] = static_cast<uint16>(index);
			}
		}
	}

	// create hardware buffers
	if(allPositionUvsList)
		m_vertexBuffers[EGFHwVertex::VERT_POS_UV] = g_renderAPI->CreateBuffer({ allPositionUvsList, numVertices }, BUFFERUSAGE_VERTEX, "EGFPosUVBuf");
	if(allTbnList)
		m_vertexBuffers[EGFHwVertex::VERT_TBN] = g_renderAPI->CreateBuffer({ allTbnList, numVertices }, BUFFERUSAGE_VERTEX, "EGFTBNBuf");
	if(allBoneWeightsList)
		m_vertexBuffers[EGFHwVertex::VERT_BONEWEIGHT] = g_renderAPI->CreateBuffer({ allBoneWeightsList, numVertices }, BUFFERUSAGE_VERTEX, "EGFBoneWBuf");
	if(allColorList)
		m_vertexBuffers[EGFHwVertex::VERT_COLOR] = g_renderAPI->CreateBuffer({ allColorList, numVertices }, BUFFERUSAGE_VERTEX, "EGFColBuf");

	m_indexBuffer = g_renderAPI->CreateBuffer(BufferInfo(allIndices, indexSize, numIndices), BUFFERUSAGE_INDEX, "EGFIdxBuffer");
	m_indexFmt = (indexSize == 2) ? INDEXFMT_UINT16 : INDEXFMT_UINT32;

	// if we using software skinning, we need to create temporary vertices
#if 0
	if (m_forceSoftwareSkinning)
	{
		m_softwareVerts = PPAllocStructArray(EGFHwVertex, numVertices);
		memcpy(m_softwareVerts, allVerts, sizeof(EGFHwVertex) * numVertices);
	}
#endif

	// done.
	delete[] allPositionUvsList;
	delete[] allTbnList;
	delete[] allBoneWeightsList;
	delete[] allColorList;

	delete[] allIndices;
}

void CEqStudioGeom::AddMotionPackage(const char* filename)
{
	if (m_readyState == MODEL_LOAD_ERROR)
		return;

	if (m_readyState != MODEL_LOAD_OK)
	{
		m_additionalMotionPackages.append(filename);
		return;
	}

	const int motionDataIdx = g_studioCache->PrecacheMotionData(filename);
	if (motionDataIdx == STUDIOCACHE_INVALID_IDX)
		return;

	ASSERT_MSG(m_motionData.isFull() == false, "MAX_MOTIONPACKAGES (%d) exceeded for model '%s'", MAX_MOTIONPACKAGES, m_name.ToCString());

	m_motionData.addUnique(motionDataIdx);
}

void CEqStudioGeom::LoadMotionPackages()
{
	// Try load default motion file
	{
		const int motionDataIdx = g_studioCache->PrecacheMotionData(fnmPathApplyExt(m_name, s_egfMotionPackageExt));
		if (motionDataIdx != STUDIOCACHE_INVALID_IDX)
			m_motionData.addUnique(motionDataIdx);
	}

	const studioHdr_t* studio = m_studio;

	// load motion packages that were specified in EGF file
	EqString packagePath;
	for (int i = 0; i < studio->numMotionPackages; i++)
	{
		packagePath = fnmPathCombine(fnmPathStripName(m_name), fnmPathApplyExt(studio->pPackage(i)->packageName, s_egfMotionPackageExt));

		const int motionDataIdx = g_studioCache->PrecacheMotionData(packagePath, m_name);
		if (motionDataIdx != STUDIOCACHE_INVALID_IDX)
		{
			ASSERT_MSG(m_motionData.isFull() == false, "MAX_MOTIONPACKAGES (%d) exceeded for model '%s'", MAX_MOTIONPACKAGES, m_name.ToCString());
			m_motionData.addUnique(motionDataIdx);
		}
	}

	// load additional external motion packages requested by user
	for (const EqString& extraMotionPackName : m_additionalMotionPackages)
	{
		const int motionDataIdx = g_studioCache->PrecacheMotionData(extraMotionPackName, m_name);
		if (motionDataIdx != STUDIOCACHE_INVALID_IDX)
		{
			ASSERT_MSG(m_motionData.isFull() == false, "MAX_MOTIONPACKAGES (%d) exceeded for model '%s'", MAX_MOTIONPACKAGES, m_name.ToCString());
			m_motionData.addUnique(motionDataIdx);
		}
	}
	m_additionalMotionPackages.clear(true);
}

void CEqStudioGeom::LoadMaterials(ArrayCRef<EqStringRef> materialNames, ArrayCRef<EqStringRef> materialSearchPaths)
{
	const int startMaterials = m_materials.numElem();

	bool hasErrors = false;
	{
		m_materials.setNum(startMaterials + materialNames.numElem());

		EqString extendPath;

		// try load materials properly
		// this is a source engine - like material loading using material paths
		int idx = 0;
		for (const EqStringRef materialName : materialNames)
		{
			for (const EqStringRef searchPath : materialSearchPaths)
			{
				if (m_materials[startMaterials + idx])
					break;

				extendPath = fnmPathCombine(searchPath, materialName);
				if (!g_matSystem->IsMaterialExist(extendPath))
					continue;

				IMaterialPtr material = g_matSystem->GetMaterial(extendPath, s_studioInstanceFormatId);
				if (!material->IsError() && !(material->GetFlags() & MATERIAL_FLAG_SKINNED))
					MsgWarning("Warning! Material '%s' shader '%s' for model '%s' is invalid\n", material->GetName(), material->GetShaderName(), m_name.ToCString());

				m_materials[startMaterials + idx] = material;
			}
			++idx;
		}

		// false-initialization of non-loaded materials
		idx = 0;
		for (const EqStringRef materialName : materialNames)
		{
			if (m_materials[startMaterials + idx])
			{
				++idx;
				continue;
			}

			m_materials[startMaterials + idx] = g_studioCache->GetErrorMaterial();
			hasErrors = true;

			if (materialName[0])
				MsgError("Couldn't load model material '%s' for '%s'\n", materialName.ToCString(), m_name.ToCString());
			else
				MsgError("Model %s has empty material name\n", m_name.ToCString());
			++idx;
		}
	}

	if (hasErrors)
	{
		MsgError("  In following search paths:");
		for (const EqStringRef& searchPath : materialSearchPaths)
			MsgError("   '%s'\n", searchPath.ToCString());
	}
}

// loads materials for studio
void CEqStudioGeom::LoadMaterials()
{
	const studioHdr_t& studio = *m_studio;

	Array<EqStringRef> materialNames(PP_SL);
	materialNames.reserve(studio.numMaterials);

	for (int i = 0; i < studio.numMaterials; i++)
		materialNames.append(studio.pMaterial(i)->materialname);

	Array<EqStringRef> searchPaths(PP_SL);
	searchPaths.reserve(studio.numMaterialSearchPaths);
	for (int i = 0; i < studio.numMaterialSearchPaths; i++)
		searchPaths.append(studio.pMaterialSearchPath(i)->searchPath);

	LoadMaterials(materialNames, searchPaths);

	int maxMaterialIdx = -1;
	for (int i = 0; i < studio.numMeshGroups; i++)
	{
		const studioMeshGroupDesc_t* pMeshGroupDesc = studio.pMeshGroupDesc(i);
		for (int j = 0; j < pMeshGroupDesc->numMeshes; j++)
			maxMaterialIdx = max(pMeshGroupDesc->pMesh(j)->materialIndex, maxMaterialIdx);
	}
	m_materialCount = maxMaterialIdx + 1;

	LoadSkinDescFile();
}

void CEqStudioGeom::QueueMaterialsLoading() const
{
	for(const IMaterialPtr& material : m_materials)
		g_matSystem->QueueLoading(material);

	if (m_impostor.material)
		g_matSystem->QueueLoading(m_impostor.material);
}

const IMaterialPtr& CEqStudioGeom::GetMaterial(int materialIdx, int skinIdx) const
{
	if (materialIdx == -1)
		return g_matSystem->GetDefaultMaterial();

	ASSERT_MSG(skinIdx >= 0, "Invalid skin idx %d for %s", skinIdx, GetName());
	ASSERT_MSG(skinIdx < GetSkinCount(), "Invalid skin idx %d for %s", skinIdx, GetName());

	skinIdx = clamp(skinIdx, 0, max(0, GetSkinCount() - 1));
	return m_materials[m_materialCount * skinIdx + materialIdx];
}

ArrayCRef<IMaterialPtr>	CEqStudioGeom::GetMaterials(int skinIdx) const
{
	ASSERT_MSG(skinIdx >= 0, "Invalid skin idx %d for %s", skinIdx, GetName());
	ASSERT_MSG(skinIdx < GetSkinCount(), "Invalid skin idx %d for %s", skinIdx, GetName());

	skinIdx = clamp(skinIdx, 0, max(0, GetSkinCount() - 1));
	return ArrayCRef(&m_materials[m_materialCount * skinIdx], m_materialCount);
}

int CEqStudioGeom::GetSkinCount() const
{
	return m_materialCount ? m_materials.numElem() / m_materialCount : 0;
}

int	CEqStudioGeom::GetSkinIdx(const char* name) const
{
	return arrayFindIndexF(m_skinNames, [name](const EqString& skinName) { return skinName.Length() && !skinName.CompareCaseIns(name); });
}

const char* CEqStudioGeom::GetSkinName(int skinIdx) const
{
	if (!m_skinNames.inRange(skinIdx) || !m_skinNames[skinIdx].Length())
		return nullptr;
	return m_skinNames[skinIdx];
}

bool CEqStudioGeom::LoadSkinDescFile()
{
	KVSection kvs;
	if (!KV_LoadFromFile(fnmPathApplyExt(m_name, s_egfSkinExt), SP_MOD, kvs))
		return false;

	const int firstMaterial = m_materials.numElem();

	FixedArray<EqStringRef, MAX_STUDIOMATERIALS> materialSearchPaths;
	for (const KVSection& searchPathSec : kvs.Keys("materialPath"))
	{
		EqStringRef searchPath;
		if (!searchPathSec.GetValues(searchPath))
			continue;
		materialSearchPaths.append(searchPath);
	}

	int loadedSkins = 0;
	for (const KVSection& skinSec : kvs.Keys(nullptr))
	{
		if (!CString::CompareCaseIns(skinSec.GetName(), "materialPath"))
			continue;

		FixedArray<EqStringRef, MAX_STUDIOMATERIALS> materialNames;
		materialNames.reserve(m_materialCount);

		if (!skinSec.ValueCount())
		{
			MsgError("materialGroup: must have material names as values!\n");
			MsgError("	usage: \"<skin name>\" \"<material1>\" \"<material2>\" ... \"<materialN>\"\n");
			return false;
		}

		if (skinSec.ValueCount() != m_materialCount)
		{
			MsgError("materialGroup: must have same material count specified (%d)!\n", m_materialCount);
			MsgError("	usage: \"<skin name>\" \"<material1>\" \"<material2>\" ... \"<materialN>\"\n");
			return false;
		}

		for (EqStringRef strValues : skinSec.Values<EqStringRef>())
			materialNames.append(strValues);

		// the skins before have no names
		m_skinNames.setNum(GetSkinCount());
		m_skinNames.append(skinSec.GetName());

		// add skin materials
		LoadMaterials(materialNames, materialSearchPaths);
		++loadedSkins;
	}

	if (!loadedSkins)
	{
		MsgWarning("Warning! '%s' has skin desc file with no skins defined\n", m_name.ToCString());
	}

	return true;
}

void CEqStudioGeom::LoadSetupBones()
{
	studioHdr_t* studio = m_studio;

	// Initialize HW data joints
	m_joints = PPNew StudioJoint[studio->numBones];

	// parse bones
	for (int i = 0; i < studio->numBones; ++i)
	{
		// copy all bone data
		const studioBoneDesc_t* bone = studio->pBone(i);

		StudioJoint& joint = m_joints[i];
		joint.bone = bone;

		// setup transformation
		joint.localTrans = identity4;
		joint.localTrans.setRotation(bone->rotation);
		joint.localTrans.setTranslation(bone->position);

		joint.parent = bone->parent;
		joint.boneId = i;
	}

	// link joints and setup transforms
	for (int i = 0; i < studio->numBones; ++i)
	{
		StudioJoint& joint = m_joints[i];
		const int parent_index = joint.parent;

		if (parent_index != -1)
			m_joints[parent_index].childs.append(i);

		if (joint.parent != -1)
			joint.absTrans = joint.localTrans * m_joints[joint.parent].absTrans;
		else
			joint.absTrans = joint.localTrans;

		joint.invAbsTrans = !joint.absTrans;
	}

	// init ik chain links
	for (int i = 0; i < studio->numIKChains; ++i)
	{
		const studioIkChain_t* ikChain = studio->pIkChain(i);
		for (int j = 0; j < ikChain->numLinks; ++j)
		{
			studioIkLink_t* ikLink = ikChain->pLink(j);
			m_joints[ikLink->bone].ikChainId = i;
			m_joints[ikLink->bone].ikLinkId = j;
		}
	}
}

int CEqStudioGeom::SelectLod(float distance) const
{
	if (r_egf_LodTest.GetInt() != -1)
		return r_egf_LodTest.GetInt();

	const studioHdr_t& studio = GetStudioHdr();
	const int numLods = studio.numLodParams;

	const int impostorLod = GetImpostorLod();
	if (impostorLod != -1 && distance > m_impostor.distance * r_egf_LodScale.GetFloat())
		return impostorLod;

	if (numLods < 2)
		return 0;

	int idealLOD = 0;

	for (int i = r_egf_LodStart.GetInt(); i < numLods; i++)
	{
		const studioLodParams_t* lodParam = studio.pLodParams(i);
		if (lodParam->flags & STUDIO_LOD_FLAG_MANUAL)
			continue;

		if (distance > lodParam->distance * r_egf_LodScale.GetFloat())
			idealLOD = i;
	}

	return idealLOD;
}

int CEqStudioGeom::FindManualLod(float value) const
{
	const studioHdr_t& studio = GetStudioHdr();
	const int numLods = studio.numLodParams;

	for (int i = 0; i < numLods; i++)
	{
		const studioLodParams_t* lodParam = studio.pLodParams(i);
		if (!(lodParam->flags & STUDIO_LOD_FLAG_MANUAL))
			continue;

		if (fsimilar(lodParam->distance, value))
		{
			return i;
			break;
		}
	}

	return -1;
}

int CEqStudioGeom::GetImpostorLod() const
{
	if (!m_impostor.indexCount || !r_egf_impostors.GetBool())
		return -1;
	return m_studio->numLodParams;
}

IGPUBufferPtr CEqStudioGeom::GetVertexBuffer(EGFHwVertex::VertexStreamId vertStream) const
{
	return m_vertexBuffers[vertStream];
}

void CEqStudioGeom::Draw(const DrawProps& drawProperties, const MeshInstanceData& instData, const RenderPassContext& passContext) const
{
	if (!drawProperties.bodyGroupFlags)
		return;

	const bool isImpostor = drawProperties.lod == GetImpostorLod();

	RenderDrawCmd drawCmd;
	drawCmd.SetInstanceFormat(drawProperties.vertexFormat ? drawProperties.vertexFormat : g_studioCache->GetGeomVertexFormat())
		.SetInstanceData(instData)
		.SetIndexBuffer(m_indexBuffer, static_cast<EIndexFormat>(m_indexFmt));

	const bool isSkinned = [&]() -> bool{
		if (isImpostor || !m_vertexBuffers[EGFHwVertex::VERT_BONEWEIGHT])
			return false;

		if (!drawProperties.boneTransforms)
			return false;

		const studioHdr_t& studio = GetStudioHdr();
		const int numBones = studio.numBones;
		ASSERT_MSG(drawProperties.boneTransforms.size >= numBones * sizeof(RenderBoneTransform), "Bones buffer size %d while required %d", drawProperties.boneTransforms.size, numBones * sizeof(RenderBoneTransform));

		return true;
	}();

	MeshInstanceFormatRef& meshInstFormat = drawCmd.instanceInfo.instFormat;

	if (isSkinned)
	{
		drawCmd.AddUniformBufferView(RenderBoneTransformID, drawProperties.boneTransforms);
		meshInstFormat.formatId = StringId24(EqString(meshInstFormat.name) + "Skinned");
	}

	// setup vertex buffers
	{
		uint setVertStreams = 0;
		int numBitsSet = 0;
		
		ArrayCRef<VertexLayoutDesc> layoutDescList = meshInstFormat.layout;
		for (int i = 0; i < layoutDescList.numElem(); ++i)
		{
			const VertexLayoutDesc& streamLayout = layoutDescList[i];
			if (numBitsSet == EGFHwVertex::VERT_COUNT)
				break;

			if (streamLayout.stepMode == VERTEX_STEPMODE_INSTANCE && drawCmd.instanceInfo.instData.buffer)
			{
				setVertStreams |= (1 << i);
				continue;
			}

			// impostor is made from the vertex ids, the shader has no vertex attributes
			if (!isImpostor && (streamLayout.userId & EGFHwVertex::EGF_FLAG))
			{
				const EGFHwVertex::VertexStreamId vertStreamId = static_cast<EGFHwVertex::VertexStreamId>(streamLayout.userId & EGFHwVertex::EGF_MASK);
				if (!m_vertexBuffers[vertStreamId])
					continue;

				if (setVertStreams & (1 << vertStreamId))
					continue;

				drawCmd.SetVertexBuffer(i, m_vertexBuffers[vertStreamId]);
				setVertStreams |= (1 << int(vertStreamId));
				++numBitsSet;
			}
		}

		if (isImpostor)
		{
			meshInstFormat.usedLayoutBits = setVertStreams;	// only the instance stream
		}
		else
		{
			meshInstFormat.usedLayoutBits &= ~7;
			meshInstFormat.usedLayoutBits |= setVertStreams;
		}
	}

	if (drawProperties.setupDrawCmd)
		drawProperties.setupDrawCmd(drawCmd);

	if (isImpostor)
	{
		IMaterial* material = m_impostor.material;
		const int materialFlagsMask = material->GetFlags() & drawProperties.materialFlags;
		if (drawProperties.excludeMaterialFlags ? materialFlagsMask > 0 : (material->GetFlags() && !materialFlagsMask))
			return;

		if (!drawProperties.skipMaterials)
			drawCmd.SetMaterial(material);

		drawCmd.SetDrawIndexed(PRIM_TRIANGLES, m_impostor.indexCount, m_impostor.firstIndex);
		g_matSystem->SetupDrawCommand(drawCmd, passContext);
		return;
	}

	const studioHdr_t& studio = GetStudioHdr();
	for (int i = 0; i < studio.numBodyGroups; ++i)
	{
		// check bodygroups for rendering
		if (!(drawProperties.bodyGroupFlags & (1 << i)))
			continue;

		const int bodyGroupLodIndex = studio.pBodyGroups(i)->lodModelIndex;
		const studioLodModel_t* lodModel = studio.pLodModel(bodyGroupLodIndex);

		// get the right LOD model number
		int bodyGroupLOD = drawProperties.lod;
		uint8 modelDescId = EGF_INVALID_IDX;
		do
		{
			modelDescId = lodModel->meshIndexes[bodyGroupLOD];
			bodyGroupLOD--;
		} while (modelDescId == EGF_INVALID_IDX && bodyGroupLOD >= 0);

		if (modelDescId == EGF_INVALID_IDX)
			continue;

		const studioMeshGroupDesc_t* modDesc = studio.pMeshGroupDesc(modelDescId);

		// render model groups that in this body group
		for (int j = 0; j < modDesc->numMeshes; ++j)
		{
			const int materialIndex = modDesc->pMesh(j)->materialIndex;

			IMaterial* material = GetMaterial(materialIndex, drawProperties.skinIdx);
			const int materialFlags = material->GetFlags();

			const int materialFlagsMask = materialFlags & drawProperties.materialFlags;
			if (drawProperties.excludeMaterialFlags && materialFlagsMask > 0)
				continue;
			else if (materialFlags && !drawProperties.excludeMaterialFlags && !materialFlagsMask)
				continue;

			if (drawProperties.setupBodyGroup)
				drawProperties.setupBodyGroup(drawCmd, material, i, j);

			if (!drawProperties.skipMaterials)
				drawCmd.SetMaterial(material);

			const HWGeomRef::MeshRef& meshRef = m_hwGeomRefs[modelDescId].meshRefs[j];
			drawCmd.SetDrawIndexed(static_cast<EPrimTopology>(meshRef.primType), meshRef.indexCount, meshRef.firstIndex);

			g_matSystem->SetupDrawCommand(drawCmd, passContext);
		}
	}
}

const BoundingBox& CEqStudioGeom::GetBoundingBox() const
{
	while (!m_studio && GetLoadingState() == MODEL_LOAD_IN_PROGRESS) // wait for hwdata
		Platform_Sleep(1);

	return m_boundingBox;
}

const char* CEqStudioGeom::GetName() const
{
	return m_name.ToCString();
}

EModelLoadingState CEqStudioGeom::GetLoadingState() const
{
	return static_cast<EModelLoadingState>(m_readyState);
}

Future<bool> CEqStudioGeom::GetLoadingFuture() const
{
	if (m_readyState != MODEL_LOAD_IN_PROGRESS)
		return Future<bool>::Succeed(m_readyState == MODEL_LOAD_OK);

	return m_loadingFuture;
}

const studioHdr_t& CEqStudioGeom::GetStudioHdr() const
{
	while (!m_studio && GetLoadingState() == MODEL_LOAD_IN_PROGRESS) // wait for hwdata
		Platform_Sleep(1);

	// the file header is checked before the loading job, so it's a file that could not be read by the job
	static const studioHdr_t s_emptyStudioHdr{};
	return m_studio ? *m_studio : s_emptyStudioHdr;
}

const StudioPhysData& CEqStudioGeom::GetPhysData() const 
{
	// physics data is loaded after the header, objects are created right after the model is requested
	EGF_LOADING_CRITICAL_SECTION(this);

	return m_physModel;
}

ArrayCRef<int> CEqStudioGeom::GetMotionDataIdxs() const
{
	while (!m_studio && GetLoadingState() == MODEL_LOAD_IN_PROGRESS) // wait for hwdata
		Platform_Sleep(1);

	return m_motionData;
}

ArrayCRef<StudioJoint> CEqStudioGeom::GetJoints() const
{
	return ArrayCRef(m_joints, GetStudioHdr().numBones);
}

static void MakeDecalTexCoord(Array<EGFHwVertex>& verts, Array<int>& indices, const DecalMakeInfo& info)
{
	ASSERT_FAIL("Not implemented");
#if 0
	const Vector3D decalSize = info.size * 2.0f;

	if (info.flags & DECAL_MAKE_FLAG_TEX_NORMAL)
	{
		int texSizeW = 1;
		int texSizeH = 1;

		ITexturePtr pTex = info.material->GetBaseTexture();

		if (pTex)
		{
			texSizeW = pTex->GetWidth();
			texSizeH = pTex->GetHeight();
		}

		Vector3D uaxis;
		Vector3D vaxis;

		Vector3D axisAngles = VectorAngles(info.normal);
		AngleVectors(axisAngles, nullptr, uaxis, vaxis);

		vaxis *= -1;

		//VectorVectors(m_surftex.Plane.normal, m_surftex.UAxis.normal, m_surftex.VAxis.normal);

		Matrix3x3 texMatrix(uaxis, vaxis, info.normal);

		const Matrix3x3 rotationMat = rotateZXY3(0.0f, 0.0f, DEG2RAD(info.texRotation));
		texMatrix = rotationMat * texMatrix;

		uaxis = texMatrix.rows[0];
		vaxis = texMatrix.rows[1];

		for (int i = 0; i < verts.numElem(); i++)
		{
			const float one_over_w = 1.0f / fabs(dot(decalSize, uaxis * uaxis) * info.texScale.x);
			const float one_over_h = 1.0f / fabs(dot(decalSize, vaxis * vaxis) * info.texScale.y);

			const float U = dot(uaxis, info.origin - verts[i].pos.xyz()) * one_over_w + 0.5f;
			const float V = dot(vaxis, info.origin - verts[i].pos.xyz()) * one_over_h - 0.5f;

			verts[i].texcoord.x = U;
			verts[i].texcoord.y = -V;
		}
	}
	else
	{
		// generate new texture coordinates
		for (int i = 0; i < verts.numElem(); i++)
		{
			verts[i].tangent = fastNormalize(verts[i].tangent);
			verts[i].binormal = fastNormalize(verts[i].binormal);
			verts[i].normal = fastNormalize(verts[i].normal);

			const float one_over_w = 1.0f / fabs(dot(decalSize, Vector3D(verts[i].tangent)));
			const float one_over_h = 1.0f / fabs(dot(decalSize, Vector3D(verts[i].binormal)));

			const Vector3D t(verts[i].tangent);
			const Vector3D b(verts[i].binormal);

			verts[i].texcoord.x = fabs(dot(info.origin - verts[i].pos.xyz(), t * sign(t)) * one_over_w + 0.5f);
			verts[i].texcoord.y = fabs(dot(info.origin - verts[i].pos.xyz(), b * sign(b)) * one_over_h + 0.5f);
		}
	}

	// it needs TBN refreshing
	for (int i = 0; i < indices.numElem(); i += 3)
	{
		const int idxs[3] = { indices[i], indices[i + 1], indices[i + 2] };

		Vector3D t, b, n;

		ComputeTriangleTBN(
			Vector3D(verts[idxs[0]].pos.xyz()),
			Vector3D(verts[idxs[1]].pos.xyz()),
			Vector3D(verts[idxs[2]].pos.xyz()),
			verts[idxs[0]].texcoord,
			verts[idxs[1]].texcoord,
			verts[idxs[2]].texcoord,
			n,
			t,
			b);

		verts[idxs[0]].tangent = t;
		verts[idxs[0]].binormal = b;
		verts[idxs[1]].tangent = t;
		verts[idxs[1]].binormal = b;
		verts[idxs[2]].tangent = t;
		verts[idxs[2]].binormal = b;
	}
#endif
}

// makes dynamic temporary decal
CRefPtr<DecalData> CEqStudioGeom::MakeDecal(const DecalMakeInfo& info, Matrix4x4* jointMatrices, int bodyGroupFlags, int lod) const
{
	ASSERT_FAIL("Not implemented");
#if 0
	if (r_egf_NoTempDecals.GetBool())
		return nullptr;

	const studioHdr_t* studio = m_studio;

	Vector3D decal_origin = info.origin;
	Vector3D decal_normal = info.normal;

	Array<EGFHwVertex> verts(PP_SL);
	Array<int> indices(PP_SL);

	Matrix4x4 tempMatrixArray[128];

	if (jointMatrices)
	{
		// Send all matrices as 4x3
		for (int i = 0; i < studio->numBones; i++)
		{
			// FIXME: kind of slowness
			tempMatrixArray[i] = (!m_joints[i].absTrans * jointMatrices[i]);
		}
	}

	BoundingBox bbox(decal_origin - info.size, decal_origin + info.size);

	// we should transform every vertex and find an intersecting ones
	for (int i = 0; i < studio->numBodyGroups; i++)
	{
		if (!(bodyGroupFlags & (1 << i)))
			continue;

		const int bodyGroupLodIndex = studio->pBodyGroups(i)->lodModelIndex;
		const studioLodModel_t* lodModel = studio->pLodModel(bodyGroupLodIndex);

		// get the right LOD model number
		int bodyGroupLOD = lod;
		uint8 modelDescId = EGF_INVALID_IDX;
		do
		{
			modelDescId = lodModel->meshIndexes[bodyGroupLOD];
			bodyGroupLOD--;
		} while (modelDescId == EGF_INVALID_IDX && bodyGroupLOD >= 0);

		if (modelDescId == EGF_INVALID_IDX)
			continue;

		const studioMeshGroupDesc_t* modDesc = studio->pMeshGroupDesc(modelDescId);

		Array<EGFHwVertex> g_verts(PP_SL);
		Array<int> g_indices(PP_SL);
		Array<int> g_orig_indices(PP_SL);

		for (int j = 0; j < modDesc->numMeshes; j++)
		{
			const studioMeshDesc_t* pMesh = modDesc->pMesh(j);

			const uint32* pIndices = pMesh->pVertexIdx(0);

			g_verts.clear();
			g_indices.clear();
			g_orig_indices.clear();

			g_verts.reserve(pMesh->numIndices);
			g_indices.reserve(pMesh->numIndices);
			g_orig_indices.reserve(pMesh->numIndices);

			const int numIndices = (pMesh->primitiveType == STUDIO_PRIM_TRI_STRIP) ? pMesh->numIndices - 2 : pMesh->numIndices;
			const int indexStep = (pMesh->primitiveType == STUDIO_PRIM_TRI_STRIP) ? 1 : 3;

			for (int k = 0; k < numIndices; k += indexStep)
			{
				// skip strip degenerates
				if (pIndices[k] == pIndices[k + 1] || pIndices[k] == pIndices[k + 2] || pIndices[k + 1] == pIndices[k + 2])
					continue;

				const int even = k % 2;	// handle flipped triangles on STUDIO_PRIM_TRI_STRIP
				
				int i0, i1, i2;
				if (even && pMesh->primitiveType == STUDIO_PRIM_TRI_STRIP)
				{
					i0 = pIndices[k + 2];
					i1 = pIndices[k + 1];
					i2 = pIndices[k];
				}
				else
				{
					i0 = pIndices[k];
					i1 = pIndices[k + 1];
					i2 = pIndices[k + 2];
				}

				EGFHwVertex v0(*pMesh->pVertex(i0));
				EGFHwVertex v1(*pMesh->pVertex(i1));
				EGFHwVertex v2(*pMesh->pVertex(i2));

				// for skinning we transform vertices but we add raw verts to decal later
				if (jointMatrices)
				{
					TransformEGFVertex(v0, tempMatrixArray);
					TransformEGFVertex(v1, tempMatrixArray);
					TransformEGFVertex(v2, tempMatrixArray);
				}

				BoundingBox vbox;
				vbox.AddVertex(v0.pos.xyz());
				vbox.AddVertex(v1.pos.xyz());
				vbox.AddVertex(v2.pos.xyz());

				// make and check surface normal
				const Vector3D normal = (v0.normal + v1.normal + v2.normal) / 3.0f;

				auto egf_vertex_comp = [](const EGFHwVertex& a, const EGFHwVertex& b) -> bool
				{
					return (a.pos == b.pos) && (a.texcoord == b.texcoord);
				};

				if (bbox.Intersects(vbox) && dot(normal, decal_normal) < 0)
				{
					// TODO: optimize using Map and HashVector3D
					g_indices.append(g_verts.addUnique(v0, egf_vertex_comp));
					g_indices.append(g_verts.addUnique(v1, egf_vertex_comp));
					g_indices.append(g_verts.addUnique(v2, egf_vertex_comp));

					g_orig_indices.append(pIndices[k]);
					g_orig_indices.append(pIndices[k + 1]);
					g_orig_indices.append(pIndices[k + 2]);
				}
			}

			MakeDecalTexCoord(g_verts, g_indices, info);

			const int start = verts.numElem();

			verts.resize(g_indices.numElem());
			indices.resize(g_indices.numElem());

			for (int k = 0; k < g_indices.numElem(); k++)
			{
				indices.append(start + g_indices[k]);

				// restore vertex position in case of skinning
				g_verts[g_indices[k]].pos = Vector4D(pMesh->pVertex(g_orig_indices[k])->point, 1.0f);
			}

			verts.append(g_verts);
		}
	}

	if (verts.numElem() && indices.numElem())
	{
		CRefPtr<DecalData> decal = CRefPtr_new(DecalData);

		decal->material = info.material;
		decal->flags = DECAL_FLAG_STUDIODECAL;
		decal->numVerts = verts.numElem();
		decal->numIndices = indices.numElem();
		decal->verts = PPAllocStructArray(EGFHwVertex, decal->numVerts);
		decal->indices = PPAllocStructArray(uint16, decal->numIndices);

		// copy geometry
		memcpy(decal->verts, verts.ptr(), sizeof(EGFHwVertex) * decal->numVerts);

		for (int i = 0; i < decal->numIndices; i++)
			decal->indices[i] = indices[i];

		return decal;
	}

#endif
	return nullptr;
}


float CEqStudioGeom::CheckIntersectionWithRay(const Vector3D& rayStart, const Vector3D& rayDir, int bodyGroupFlags, int lod) const
{
	float f1, f2;
	if(!m_boundingBox.IntersectsRay(rayStart, rayDir, f1, f2))
		return F_INFINITY;

	float best_dist = F_INFINITY;

	const studioHdr_t& studio = GetStudioHdr();

	for(int i = 0; i < studio.numBodyGroups; i++)
	{
		if (!(bodyGroupFlags & (1 << i)))
			continue;

		const int bodyGroupLodIndex = studio.pBodyGroups(i)->lodModelIndex;
		const studioLodModel_t* lodModel = studio.pLodModel(bodyGroupLodIndex);

		// get the right LOD model number
		int bodyGroupLOD = lod;
		uint8 modelDescId = EGF_INVALID_IDX;
		do
		{
			modelDescId = lodModel->meshIndexes[bodyGroupLOD];
			bodyGroupLOD--;
		} while (modelDescId == EGF_INVALID_IDX && bodyGroupLOD >= 0);

		if (modelDescId == EGF_INVALID_IDX)
			continue;

		const studioMeshGroupDesc_t* modDesc = studio.pMeshGroupDesc(modelDescId);

		for(int j = 0; j < modDesc->numMeshes; j++)
		{
			const studioMeshDesc_t* pMesh = modDesc->pMesh(j);

			const uint32* pIndices = pMesh->pVertexIdx(0);

			const int numIndices = (pMesh->primitiveType == STUDIO_PRIM_TRI_STRIP) ? pMesh->numIndices - 2 : pMesh->numIndices;
			const int indexStep = (pMesh->primitiveType == STUDIO_PRIM_TRI_STRIP) ? 1 : 3;

			for (int k = 0; k < numIndices; k += indexStep)
			{
				// skip strip degenerates
				if (pIndices[k] == pIndices[k+1] || pIndices[k] == pIndices[k+2] || pIndices[k+1] == pIndices[k+2])
					continue;

				const int even = k % 2; // handle flipped triangles on STUDIO_PRIM_TRI_STRIP

				Vector3D v0, v1, v2;
				if (even && pMesh->primitiveType == STUDIO_PRIM_TRI_STRIP)
				{
					v0 = pMesh->pPosUvs(pIndices[k + 2])->point;
					v1 = pMesh->pPosUvs(pIndices[k + 1])->point;
					v2 = pMesh->pPosUvs(pIndices[k])->point;
				}
				else
				{
					v0 = pMesh->pPosUvs(pIndices[k])->point;
					v1 = pMesh->pPosUvs(pIndices[k + 1])->point;
					v2 = pMesh->pPosUvs(pIndices[k + 2])->point;
				}

				float dist = F_INFINITY;
				if(IsRayIntersectsTriangle(v0,v1,v2, rayStart, rayDir, dist, true))
				{
					if(dist < best_dist && dist > 0)
						best_dist = dist;
				}
			}
		}
	}

	return best_dist;
}