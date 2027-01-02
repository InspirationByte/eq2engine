//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium particles renderer
//				A part of particle system
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "SpriteBuilder.h"

class CViewParams;
class maVolume;
class IGPURenderPassRecorder;
class IGPUCommandRecorder;
struct AtlasEntry;
struct VertexLayoutDesc;
struct RenderPassContext;

class IGPUBuffer;
using IGPUBufferPtr = CRefPtr<IGPUBuffer>;

class IVertexFormat;
using IVertexFormatPtr = CRefPtr<IVertexFormat>;

class IMaterial;
using IMaterialPtr = CRefPtr<IMaterial>;

using PFXAtlasRef = int;

static constexpr const PFXAtlasRef PFX_ATLAS_REF_INVALID = -1;

// particle vertex with color
struct PFXVertex
{
	static const VertexLayoutDesc& GetVertexLayoutDesc();

	PFXVertex() = default;
	PFXVertex(const maVec3& p, const maVec2& t, const ColorRGBA& c);
	
	maVec3		point;
	TVec2D<half>	texcoord;
	uint			color{ 0xffffffff };
};

//
// Particle batch for creating primitives
//
class CParticleBatch : public CSpriteBuilder<PFXVertex>
{
	friend class CParticleRenderer;

public:
	virtual	~CParticleBatch();

	void				UpdateVBO(IGPUCommandRecorder* bufferUpdateCmds);
	void				UpdateVBO(IGPUCommandRecorder* bufferUpdateCmds, IGPUBufferPtr& vertBuffer, IGPUBufferPtr& indexBuffer);
	void				Render(const RenderPassContext& passContext, IGPUCommandRecorder* bufferUpdateCmds = nullptr);
	void				Render(const RenderPassContext& passContext, IGPUBufferPtr& vertBuffer, IGPUBufferPtr& indexBuffer, IGPUCommandRecorder* bufferUpdateCmds = nullptr);

	// allocates a fixed strip for further use.
	// returns vertex start index. Returns -1 if failed
	int					AllocateGeom( int nVertices, int nIndices, PFXVertex** verts, uint16** indices, bool preSetIndices = false );
	void				AddParticleStrip(PFXVertex* verts, int nVertices);

	// CParticleRenderer does not draw the batch, its owner calls UpdateVBO and Render
	void				SetManualDraw(bool enable) { m_manualDraw = enable; }

	const IMaterialPtr&	GetMaterial() const	{ return m_material; }

	const AtlasEntry&	GetEntry(int idx) const;
	const AtlasEntry*	FindEntry(const char* pszName) const;
	int					FindEntryIndex(const char* pszName) const;

	int					GetEntryCount() const;

protected:

	void				Init(const char* pszMaterialName, bool bCreateOwnVBO = false, int maxQuads = 16384);
	void				Shutdown();

	IMaterialPtr		m_material;
	IGPUBufferPtr		m_vertexBuffer;
	IGPUBufferPtr		m_indexBuffer;
	bool				m_manualDraw{ false };
};

//------------------------------------------------------------------------------------

class CParticleRenderer
{
	friend class CParticleBatch;
	friend class CShadowDecalRenderer;

public:
	void				Init();
	void				Shutdown();
	bool				IsInitialized() const { return m_initialized; }

	CParticleBatch*		CreateBatch(const char* materialName, bool createOwnVBO = false, int maxQuads = 16384, CParticleBatch* insertAfter = nullptr);
	CParticleBatch*		FindBatch(const char* materialName) const;
	bool				GetBatchAndRectangle(PFXAtlasRef atlasRef, CParticleBatch*& batch, maRect& rect) const;
	maRect			GetRectangle(PFXAtlasRef atlasRef) const;

	void				PreloadMaterials();

	PFXAtlasRef			FindAtlasRef(const char* name) const;
	int					AllocateGeom(PFXAtlasRef atlasRef, int vertCount, int indexCount, PFXVertex** verts, uint16** indices, bool preSetIndices = false);

	// prepares render buffers and sends renderables to ViewRenderer
	void				UpdateBuffers(IGPUCommandRecorder* bufferUpdateCmds);

	void				Render(const RenderPassContext& passContext, IGPUCommandRecorder* bufferUpdateCmds = nullptr);
	void				ClearBuffers();

protected:
	bool				InitBuffers();
	bool				ShutdownBuffers();

	Array<CParticleBatch*>	m_batchs{ PP_SL };
	IVertexFormatPtr	m_vertexFormat{ nullptr };
	bool				m_initialized{ false };
	bool				m_drawing{ false };		// from UpdateBuffers to ClearBuffers, nothing can be added to the batches
};

//------------------------------------------------------------------------------------

enum EEffectFlags
{
	EFFECT_FLAG_LOCK_X				= (1 << 0),
	EFFECT_FLAG_LOCK_Y				= (1 << 1),
	EFFECT_FLAG_ALWAYS_VISIBLE		= (1 << 2),
	EFFECT_FLAG_NO_DEPTHTEST		= (1 << 3),
	EFFECT_FLAG_RADIAL_ALIGNING		= (1 << 4),
};

struct PFXBillboard
{
	PFXAtlasRef	atlasRef;
	uint		color;

	maVec3	origin;
	maVec3	lockDir;
	maVec2	size{ 1.0f, 1.0f };
	
	float		zAngle { 1.0f };
	int			flags { 0 };
};

// draws particle
void Effects_DrawBillboard(const PFXBillboard& effect, const CViewParams& view, const maVolume* frustum = nullptr);
void Effects_DrawBillboard(const PFXBillboard& effect, const maMat4& viewMatrix, const maVolume* frustum = nullptr);

//------------------------------------------------------------------------------------

extern CStaticAutoPtr<CParticleRenderer> g_pfxRender;

