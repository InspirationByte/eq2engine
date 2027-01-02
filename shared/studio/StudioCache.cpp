//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: EGF Model cache
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ConVar.h"
#include "core/ConCommand.h"
#include "utils/KeyValues.h"

#include "materialsystem1/IMaterialSystem.h"

#include "StudioCache.h"
#include "StudioGeom.h"
#include "studiofile/StudioLoader.h"

using namespace Threading;

CStaticAutoPtr<CStudioCache> g_studioCache;
static CEqReadWriteLock s_studioCacheRWLock;
static CEqMutex s_studioErrorMaterialMutex;
static CEqMutex s_studioPrecacheMutex;

DECLARE_CVAR(job_modelLoader, "1", "Load models in parallel threads", 0);
DECLARE_CMD(studio_cacheInfo, "Print loaded EGF and motion packages", CV_CHEAT)
{
	g_studioCache->PrintLoaded();
}

CStudioCache::CStudioCache() = default;
CStudioCache::~CStudioCache() = default;

void CStudioCache::Init(CEqJobManager* jobMng)
{
	m_jobMng = jobMng;
}

void CStudioCache::Shutdown()
{
	ReleaseCache();
	m_jobMng = nullptr;
	m_errorMaterial = nullptr;
}

CEqJobManager* CStudioCache::GetJobMng() const
{
	ASSERT_MSG(m_jobMng, "Studio cache is not initialized");
	return m_jobMng; 
}

IMaterialPtr CStudioCache::GetErrorMaterial() const
{
	// called by model loading jobs
	CScopedMutex m(s_studioErrorMaterialMutex);

	if (!m_errorMaterial)
	{
		KVSection overdrawParams;
		overdrawParams.SetName("Skinned"); // set shader
		overdrawParams.SetKey("BaseTexture", "error");

		m_errorMaterial = g_matSystem->CreateMaterial("_studioErrorMaterial", &overdrawParams);
		m_errorMaterial->LoadShaderAndTextures();
	}

	return m_errorMaterial;
}

IVertexFormat* CStudioCache::GetGeomVertexFormat() const
{
	if (!m_egfFormat)
	{
		FixedArray<VertexLayoutDesc, 4> egfVertexLayout;
		egfVertexLayout.append(EGFHwVertex::PositionUV::GetVertexLayoutDesc());
		egfVertexLayout.append(EGFHwVertex::TBN::GetVertexLayoutDesc());
		egfVertexLayout.append(EGFHwVertex::BoneWeights::GetVertexLayoutDesc());
		egfVertexLayout.append(EGFHwVertex::Color::GetVertexLayoutDesc());
		m_egfFormat = g_renderAPI->CreateVertexFormat("EGFVertex", egfVertexLayout);
	}
	return m_egfFormat;
}

// caches model and returns it's index
int CStudioCache::PrecacheModel(const char* fileName)
{
	if(!fileName || *fileName == 0)
		return STUDIOCACHE_INVALID_IDX;

	EqString nameStr(fileName);
	fnmPathFixSeparators(nameStr);

	if (!fnmPathHasExt(nameStr))
		nameStr = fnmPathApplyExt(nameStr, s_egfGeomExt);

	const int nameHash = StringId24(nameStr, true);
	{
		CScopedReadLocker m(s_studioCacheRWLock);
		auto foundIt = m_geomCacheIndex.find(nameHash);

		if (!foundIt.atEnd())
			return *foundIt;
	}

	// one thread loads a new model, others wait to find it in the cache.
	// LoadModel may take s_studioCacheRWLock for motion packages
	CScopedMutex precacheLock(s_studioPrecacheMutex);
	{
		CScopedReadLocker m(s_studioCacheRWLock);
		auto foundIt = m_geomCacheIndex.find(nameHash);

		if (!foundIt.atEnd())
			return *foundIt;
	}

	DevMsg(DEVMSG_CORE, "Loading model '%s'\n", nameStr.ToCString());

	CEqStudioGeomPtr model = CRefPtr_new(CEqStudioGeom);
	if (!model->LoadModel(nameStr, job_modelLoader.GetBool()))
		return STUDIOCACHE_INVALID_IDX;

	int newCacheIdx = STUDIOCACHE_INVALID_IDX;
	{
		CScopedWriteLocker m(s_studioCacheRWLock);
		if (m_geomFreeCacheSlots.numElem())
		{
			newCacheIdx = m_geomFreeCacheSlots.popBack();
			m_geomCachedList[newCacheIdx] = model;
		}
		else
		{
			newCacheIdx = m_geomCachedList.append(model);
		}

		model->m_nameHash = nameHash;
		model->m_cacheIdx = newCacheIdx;

		m_geomCacheIndex.insert(nameHash, newCacheIdx);
	}

	return newCacheIdx;
}

// returns count of cached models
int	CStudioCache::GetModelCount() const
{
	return m_geomCachedList.numElem();
}

CEqStudioGeom* CStudioCache::GetModel(int index) const
{
	CScopedReadLocker m(s_studioCacheRWLock);

	if (index <= STUDIOCACHE_INVALID_IDX)
		return m_geomCachedList[0];

	CEqStudioGeom* model = m_geomCachedList[index];
	if (model && model->GetLoadingState() != MODEL_LOAD_ERROR)
		return model;

	// return default error model
	return m_geomCachedList[0];
}

bool CStudioCache::CanFreeModel(int index) const
{
	CScopedReadLocker m(s_studioCacheRWLock);

	// index 0 is the default error model
	if (index <= 0 || !m_geomCachedList.inRange(index))
		return false;

	// loading jobs use the model without holding it
	const CEqStudioGeom* model = m_geomCachedList[index];
	return model && model->GetLoadingState() != MODEL_LOAD_IN_PROGRESS && model->Ref_Count() == 1;
}

bool CStudioCache::FreeModel(int index)
{
	if (!CanFreeModel(index))
		return false;

	// deleted after the lock is released
	CEqStudioGeomPtr model;
	{
		CScopedWriteLocker m(s_studioCacheRWLock);
		model = std::move(m_geomCachedList[index]);

		m_geomCacheIndex.remove(model->m_nameHash);
		m_geomFreeCacheSlots.append(index);
	}
	return true;
}

int	CStudioCache::GetMotionDataCount() const
{
	return m_motionCachedList.numElem();
}

const StudioMotionData* CStudioCache::GetMotionData(int index) const
{
	if (index <= STUDIOCACHE_INVALID_IDX)
		return nullptr;

	return m_motionCachedList[index];
}

int	CStudioCache::PrecacheMotionData(const char* fileName, const char* requestedBy /*= nullptr*/)
{
	if (!fileName || *fileName == 0)
		return STUDIOCACHE_INVALID_IDX;

	EqString nameStr(fileName);
	fnmPathFixSeparators(nameStr);

	if (!fnmPathHasExt(nameStr))
		nameStr = fnmPathApplyExt(nameStr, s_egfMotionPackageExt);

	const int nameHash = StringId24(nameStr, true);
	{
		CScopedReadLocker m(s_studioCacheRWLock);
		auto foundIt = m_motionCacheIndex.find(nameHash);

		if (!foundIt.atEnd())
			return *foundIt;
	}

	DevMsg(DEVMSG_CORE, "Loading motion package '%s'\n", nameStr.ToCString());

	StudioMotionData loadedMotionData;
	if(!Studio_LoadMotionData(nameStr, loadedMotionData))
	{
		if(requestedBy)
			MsgError("Cannot open motion data package '%s' requested by '%s'!\n", nameStr.ToCString(), requestedBy);
		return STUDIOCACHE_INVALID_IDX;
	}

	int newCacheIdx = STUDIOCACHE_INVALID_IDX;
	{
		CScopedWriteLocker m(s_studioCacheRWLock);

		StudioMotionData* motionData = PPNew StudioMotionData(std::move(loadedMotionData));
		if (m_motionFreeCacheSlots.numElem())
		{
			newCacheIdx = m_motionFreeCacheSlots.popBack();
			m_motionCachedList[newCacheIdx] = motionData;
		}
		else
		{
			newCacheIdx = m_motionCachedList.append(motionData);
		}

		motionData->name = fnmPathStripExt(fnmPathExtractName(nameStr));
		motionData->nameHash = nameHash;
		motionData->cacheIdx = newCacheIdx;

		m_motionCacheIndex.insert(nameHash, newCacheIdx);
	}

	return newCacheIdx;
}

void CStudioCache::FreeMotionData(int index)
{
	CScopedWriteLocker m(s_studioCacheRWLock);

	if (!m_motionCachedList[index])
		return;

	StudioMotionData& motionData = *m_motionCachedList[index];
	m_motionCacheIndex.remove(motionData.nameHash);
	m_motionFreeCacheSlots.append(index);

	Studio_FreeMotionData(motionData);

	SAFE_DELETE(m_motionCachedList[index]);
}

void CStudioCache::ReleaseCache()
{
	for (const CEqStudioGeomPtr& model : m_geomCachedList)
	{
		if (!model)
			continue;

		// loading jobs use the model without holding it
		EGF_LOADING_CRITICAL_SECTION(model);

		model->m_cacheIdx = STUDIOCACHE_INVALID_IDX;
		if (model->Ref_Count() > 1)
		{
			// only the empty model is left to the users, the data and GPU resources must not outlive the cache
			DevMsg(DEVMSG_CORE, "ReleaseCache: model '%s' is still in use (%d refs)\n", model->GetName(), model->Ref_Count() - 1);
			model->DestroyModel();
		}
	}

	for (StudioMotionData* motionData : m_motionCachedList)
	{
		if (!motionData)
			continue;

		Studio_FreeMotionData(*motionData);
		delete motionData;
	}

	m_geomCachedList.clear(true);
	m_geomCacheIndex.clear(true);
	m_geomFreeCacheSlots.clear(true);

	m_motionCacheIndex.clear(true);
	m_motionCachedList.clear(true);
	m_motionFreeCacheSlots.clear(true);

	m_egfFormat = nullptr;
	m_errorMaterial = nullptr;
}

// prints loaded models to console
void CStudioCache::PrintLoaded() const
{
	MsgInfo("Cached geom count: %d\n", m_geomCachedList.numElem());
	for (int i = 0; i < m_geomCachedList.numElem(); ++i)
	{
		CEqStudioGeom* geom = m_geomCachedList[i];
		if(geom)
			Msg("  %d: %s\n", i, geom->GetName());
	}
	MsgInfo("Cached motion package count: %d\n", m_motionCachedList.numElem());
	for (int i = 0; i < m_motionCachedList.numElem(); ++i)
	{
		const StudioMotionData* motionData = m_motionCachedList[i];
		if (motionData && motionData->cacheIdx >= 0)
			Msg("  %d: %s\n", i, motionData->name.ToCString());
	}
	MsgInfo("--- end\n");
}
