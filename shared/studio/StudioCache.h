//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: EGF Model cache
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "materialsystem1/IMaterial.h"
#include "materialsystem1/renderers/IVertexFormat.h"
#include "egf/model.h"

class CEqJobManager;
class CEqStudioGeom;
using CEqStudioGeomPtr = CRefPtr<CEqStudioGeom>;

static constexpr const int STUDIOCACHE_INVALID_IDX = -1;

//-------------------------------------------------------------------------------------
// Model cache implementation
//-------------------------------------------------------------------------------------

class CStudioCache
{
public:
	CStudioCache();
	~CStudioCache();

	void					Init(CEqJobManager* jobMng);
	void					Shutdown();

	CEqJobManager*			GetJobMng() const;

	int						GetModelCount() const;
	CEqStudioGeom*			GetModel(int index) const;
	int						PrecacheModel(const char* modelName);

	// Deletes the model if it's loaded and only the cache holds it. Everything that keeps a model must hold CEqStudioGeomPtr.
	// Call it when no other thread takes models from the cache.
	bool					CanFreeModel(int index) const;
	bool					FreeModel(int index);

	int						GetMotionDataCount() const;
	const StudioMotionData*	GetMotionData(int index) const;
	int						PrecacheMotionData(const char* fileName, const char* requestedBy = nullptr);
	void					FreeMotionData(int index);

	void					ReleaseCache();

	IVertexFormat*			GetGeomVertexFormat() const;
	IMaterialPtr			GetErrorMaterial() const;

	void					PrintLoaded() const;

private:

	CEqJobManager*				m_jobMng{ nullptr };

	Map<int, int>				m_geomCacheIndex{ PP_SL };
	Array<CEqStudioGeomPtr>		m_geomCachedList{ PP_SL };
	Array<int>					m_geomFreeCacheSlots{ PP_SL };

	Map<int, int>				m_motionCacheIndex{ PP_SL };
	Array<StudioMotionData*>	m_motionCachedList{ PP_SL };
	Array<int>					m_motionFreeCacheSlots{ PP_SL };

	mutable IVertexFormatPtr	m_egfFormat{ nullptr };
	mutable IMaterialPtr		m_errorMaterial;
};

// model cache manager
extern CStaticAutoPtr<CStudioCache> g_studioCache;

#define PrecacheStudioModel(mod) g_studioCache->PrecacheModel(mod)