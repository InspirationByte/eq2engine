//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2024
//////////////////////////////////////////////////////////////////////////////////
// Description: GRIM - GPU-driven Rendering and Instance Manager
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "GrimDefs.h"
#include "GrimSynchronizedPool.h"
#include "materialsystem1/IMaterialSystem.h"

class GRIMBaseInstanceAllocator;
class CEqStudioGeom;
struct RenderPassContext;

struct GRIMDrawSettings
{
	int				groupMaskInclude{ (int)COM_UINT_MAX };
	int				groupMaskExclude{ 0 };
	int				overrideLodIdx{ -1 };
	bool			waitForMaterials{ false };
	bool			forceSoftware{ false };
	bool			skipOcclusionCulling{ false };

	bool			dbgDrawIndices{ false };
};

// Bind group of buffers that is created again only when its pipeline, group or buffer views change.
// Creating a bind group allocates the descriptors of the RHI binding set, so a group of the per view
// buffers is kept between frames instead of being created by every dispatch.
struct GRIMCachedBindGroup
{
	IGPUBindGroup*			Get(IGPUComputePipeline* pipeline, const BindGroupDesc& bindGroupDesc);

private:
	struct BufferEntry
	{
		IGPUBufferPtr	buffer;		// keeps the buffer, its pointer is not reused while the group exists
		int64			offset{ 0 };
		int64			size{ 0 };
		int				binding{ 0 };
	};
	static constexpr int MAX_BUFFERS = 8;

	IGPUBindGroupPtr		m_bindGroup;
	IGPUComputePipelinePtr	m_pipeline;
	FixedArray<BufferEntry, MAX_BUFFERS> m_buffers;
	int						m_groupIdx{ -1 };
};

struct GRIMRenderState
{
	BitArray				visibleArchetypes{ PP_SL, 128 };		/// archetypes which are visible in this state.
	BitArray				activeDrawInvocations{ PP_SL, 128 };	/// draw invocations that are active
	Array<GPUDrawIndexedIndirectCmd> drawCommands{ PP_SL };			/// contents of drawInvocationsBuffer, software mode only
	IGPUBufferPtr			drawInvocationsBuffer;					/// indirect draw invocations buffer which is pointing to instanceIdsBuffer
	IGPUBufferPtr			instanceIdsBuffer;						/// visible instance Ids

	IGPUBufferPtr			drawInvocationsReadbackBuffer;
	IGPUBuffer::MapFuture	drawInvocationsReadbackFuture;

	int						groupMaskInclude{ (int)COM_UINT_MAX };
	int						groupMaskExclude{ 0 };
	int						drawCallMaterialGroupByFlags{ 0 };
	bool					forceSoftware{ false };					/// culls this view on the CPU: no readback to wait for, suits views with few instances
	uint					drawFrame{ COM_UINT_MAX };
	const char*				dbgName{ nullptr };						/// view name in the GRIM debug UI
	Array<IMaterialPtr>*	notLoadedMaterials{ nullptr };			/// optional, Draw adds materials of the commands it skipped because they are still loading

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	// filled by PrepareDraw for the GRIM debug UI
	struct DbgStats
	{
		int		instances{ 0 };			// instances to prepare
		int		gridCells{ 0 };			// 0 when the grid is off
		int		testedGridCells{ 0 };		// cells with instances walked by the ring walk or all cells (GPU, after the readback)
		int		visibleGridCells{ 0 };
		int		visibleGridBlocks{ 0 };
		int		filterBound{ 0 };		// upper bound of instances after the filter pass (GPU grid: after the readback)
		int		drawnInstances{ 0 };	// instances of the draw commands (lods x batches), known after the readback
		bool	software{ false };
	};
	DbgStats				dbgStats;
#endif

	// these buffers are intermediate ones
	// and cached there for performance.
	uint					instBindGroupUpdateToken{ 0 };
	IGPUBindGroupPtr		instBindGroup;

	struct BindGroups
	{
		GRIMCachedBindGroup	filterInstances;
		GRIMCachedBindGroup	filterResult;
		GRIMCachedBindGroup	cullDispatchArgs;
		GRIMCachedBindGroup	fillDispatchArgs;
		GRIMCachedBindGroup	initBounds;
		GRIMCachedBindGroup	fillInstances;
		GRIMCachedBindGroup	fillDrawData;
		GRIMCachedBindGroup	indirectDrawData;
	} bindGroups;

	IGPUBufferPtr			filterParamsBuffer;
	IGPUBufferPtr			visibleGridBlocksBuffer;
	IGPUBufferPtr			gridBlocksCountBuffer;		// GRIMGridBlocksCount: indirect dispatch of the grid filter, statistics
	IGPUBufferPtr			cullDispatchArgsBuffer;		// indirect dispatch of the cull pass, CalcIndirectWorkGroups of the filter result
	IGPUBufferPtr			fillDispatchArgsBuffer;		// indirect dispatch of FillInstanceIds
	IGPUBufferPtr			filteredInstancesBuffer;
	IGPUBufferPtr			filteredInstancesCountBuffer;	// apart from filteredInstancesBuffer, D3D11 binds a buffer to one UAV slot of a pass
	IGPUBufferPtr			culledInstanceInfosBuffer;
	IGPUBufferPtr			culledInstanceCountBuffer;
	IGPUBufferPtr			drawInstanceBoundsBuffer;
	IGPUBufferPtr			boundFirstIdxBuffer;

	struct ListItm
	{
		uint16 id{ USHRT_MAX };
		uint16 next{ USHRT_MAX };
	};
	Array<ListItm>			drawInfoLinkList{ PP_SL };
};

class GRIMBaseRenderer : public IShaderMeshInstanceProvider
{
	template<typename T>
	using Pool = GRIMSyncrhronizedPool<T>;

	friend class GRIMInstanceDebug;

public:
	GRIMBaseRenderer(GRIMBaseInstanceAllocator& allocator);

	virtual void			Init();
	virtual void			Shutdown();

	GRIMArchetype			CreateStudioDrawArchetype(const CEqStudioGeom* geom, IVertexFormat* vertFormat, uint bodyGroupFlags = 0, int skinIdx = 0, ArrayCRef<GPUBufferView> extraVertexBuffers = nullptr, uint extraLayoutBits = 0);
	GRIMArchetype			CreateDrawArchetype(const GRIMArchetypeDesc& desc);
	void					DestroyDrawArchetype(GRIMArchetype id);
	void					UpdateDrawArchetype(GRIMArchetype id, const GRIMArchetypeDesc& desc);

	void					SyncArchetypes(IGPUCommandRecorder* cmdRecorder);

	GRIMDrawSettings&		GetDrawSettings() { return m_drawSettings; }
	const GRIMDrawSettings&	GetDrawSettings() const { return m_drawSettings; }
	void					SetDrawSettings(const GRIMDrawSettings& settings) { m_drawSettings = settings; }

	bool					IsSoftwareMode() const;
	bool					IsSoftwareMode(const GRIMRenderState& renderState) const { return renderState.forceSoftware || IsSoftwareMode(); }

	void					PrepareDraw(IGPUCommandRecorder* cmdRecorder, GRIMRenderState& renderState, int maxNumberOfObjects = -1);
	void					PostPrepareDraw(GRIMRenderState& renderState);
	// dbgPassName labels the call in the GRIM debug UI
	void					Draw(GRIMRenderState& renderState, const RenderPassContext& renderCtx, const char* dbgPassName = nullptr);

protected:

	struct IntermediateState;
	struct DrawInfo;
	struct ArchetypeInfo;

	struct GPUIndexedBatch;
	struct GPULodInfo;
	struct GPULodList;
	struct GPUInstanceBound;
	struct GPUInstanceInfo;

	maIntVec2		VisCalcWorkSize(int length) const;

	bool			IsSync() const;
	void			DbgValidate() const;
	EqStringRef		DbgGetArchetypeName(GRIMArchetype archetypeId) const;
	void			DbgInvalidateAllData();

	// world bounds of the instance in the spatial grid; false puts it in the grid cell that is never culled
	virtual bool	GetInstanceGridBounds(int instanceId, maBox& outBounds) const { return false; }

	// spatial grid cell test against the view; the cell bounds contain the bounds of its instances
	virtual bool	IsGridCellVisible(const GRIMRenderState& renderState, const maBox& cellBounds) const { return true; }

	// view position and the real distance to the farthest drawn point; the grid is walked
	// in rings around the view cell and cells farther than maxDistance are skipped.
	// false: all cells are tested by IsGridCellVisible only
	virtual bool	GetGridView(const GRIMRenderState& renderState, maVec3& outViewPos, float& outMaxDistance) const { return false; }
	void			CollectGridBlocks(IntermediateState& intermediate);

	// GPU grid cell pass: appends the instance blocks of the visible cells to visibleGridBlocksBuffer
	// (int2: block index, instance count) and counts them in gridBlocksCountBuffer (GRIMGridBlocksCount,
	// zeroed with dispatch y and z set to 1). The default collects the blocks on the CPU (CollectGridBlocks).
	virtual void	CullGridCells_Compute(IntermediateState& intermediate);

	// computes the indirect dispatch work groups of a GPUVIS_GROUP_SIZE pass over a pass result count
	// (the first int of countBuffer); outDispatchArgs is created on demand. The pass that reads the count
	// must not use the count buffer as its indirect arguments.
	void			CalcIndirectWorkGroups(IGPUComputePassRecorder* computeRecorder, const GPUBufferView& countBuffer, IGPUBufferPtr& outDispatchArgs, GRIMCachedBindGroup& bindGroup) const;

	void			FilterInstances_Compute(IntermediateState& intermediate);
	void			FilterInstances_Software(IntermediateState& intermediate);

	virtual void	VisibilityCullInstances_Compute(IntermediateState& intermediate) = 0;
	virtual void	VisibilityCullInstances_Software(IntermediateState& intermediate) = 0;

	void			UpdateInstanceBounds_Compute(IntermediateState& intermediate);
	void			UpdateInstanceBounds_Software(IntermediateState& intermediate);

	void			UpdateIndirectInstances_Compute(IntermediateState& intermediate);
	void			UpdateIndirectInstances_Software(IntermediateState& intermediate);

	void			InitDrawArchetype(GRIMArchetype slot, const CEqStudioGeom* geom, IVertexFormat* vertFormat, uint bodyGroupFlags, int skinIdx, ArrayCRef<GPUBufferView> extraVertexBuffers, uint extraLayoutBits);
	void			InitDrawArchetype(GRIMArchetype slot, const GRIMArchetypeDesc& desc);
	GRIMArchetype	AllocArchetypeSlot();
	void			DestroyArchetypeData(GRIMArchetype slot);

	bool			IsValidDrawInfo(int cmdIdx) const;
	void			AddArchetypeDrawInfos(Array<DrawInfo>& drawInfos);
	int				AllocDrawInfoRange(int count);
	void			FreeDrawInfoRange(int firstCmdIdx, int count);

	struct PendingDesc
	{
		enum Type {
			TYPE_STUDIO,
			TYPE_GRIM
		};

		GRIMArchetypeDesc desc;
		struct GRIMStudioDesc {
			const CEqStudioGeom*	geom;
			IVertexFormat*			vertFormat;
			uint					bodyGroupFlags;
			int						skinIdx;
		} egfDesc;

		Array<GPUBufferView>	extraVertexBuffers{ PP_SL };
		uint					extraLayoutBits{ 0 };
		GRIMArchetype			slot{ GRIM_INVALID_ARCHETYPE };
		Type					type{};
		bool					isUpdate{ false };
	};
	Array<PendingDesc>			m_pendingArchetypes{ PP_SL };
	Array<GRIMArchetype>		m_pendingDeletion{ PP_SL };

	struct DrawInfoRange
	{
		int		first{ 0 };
		int		count{ 0 };
	};

	GRIMBaseInstanceAllocator&	m_instAllocator;

	// Draw info index is the indirect command index. Draw infos of an archetype occupy
	// one contiguous range sorted by material and topology so they can be drawn with multi-draw.
	Array<DrawInfo>				m_drawInfos{ PP_SL };
	Array<DrawInfoRange>		m_drawInfoFreeRanges{ PP_SL };	// sorted by first index
	int							m_numDrawInfos{ 0 };
	Pool<GPUIndexedBatch>		m_drawBatchs{ GRIMResource::BUFFER, "GPUIndexedBatch", PP_SL };
	Pool<GPULodInfo>			m_drawLodInfos{ GRIMResource::BUFFER, "GPULodInfo", PP_SL };
	Pool<GPULodList>			m_drawLodsList{ GRIMResource::BUFFER, "GPULodList", PP_SL };

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	BitArray					m_dbgHiddenArchetypes{ PP_SL };

	// one Draw call
	struct DbgDrawStats
	{
		const GRIMRenderState*		state{ nullptr };
		const char*					viewName{ nullptr };
		const char*					passName{ nullptr };
		GRIMRenderState::DbgStats	prepare;
		int							drawCommands{ 0 };		// active draw commands accepted by the pass
		int							rejectedCommands{ 0 };	// rejected by the pass material filter
		int							materials{ 0 };
		int							drawCalls{ 0 };
		int							archetypes{ 0 };
		BitArray					drawnArchetypes{ PP_SL };	// archetypes with draw commands accepted by the pass
	};
	Array<DbgDrawStats>			m_dbgDrawStats{ PP_SL };		// current frame
	Array<DbgDrawStats>			m_dbgLastDrawStats{ PP_SL };	// last completed frame, shown in the debug UI
	uint						m_dbgUIDrawFrame{ 0 };			// draw frame of the last debug UI of this renderer

	// Draw collects its statistics only while the debug UI of the renderer is shown
	bool						DbgIsDrawStatsEnabled() const;
#endif

	IGPUBufferPtr				m_updDataBuffer;
	IGPUBufferPtr				m_updIdxsBuffer;

	IGPUComputePipelinePtr		m_filterInstancesPipeline;
	IGPUComputePipelinePtr		m_filterGridInstancesPipeline;
	IGPUComputePipelinePtr		m_filterCalcWorkGroupsPipeline;
	IGPUComputePipelinePtr		m_cullInstancesPipeline;
	IGPUBindingLayoutPtr		m_cullInstancesBindingLayout;
	IGPUComputePipelinePtr		m_initBoundsPipeline;
	IGPUComputePipelinePtr		m_fillInstanceIdsPipeline;
	IGPUComputePipelinePtr		m_prepareDrawIndirectPipeline;

	IGPUBindGroupPtr			m_cullBindGroup0;
	IGPUBindGroupPtr			m_updateBindGroup0;

	GRIMDrawSettings			m_drawSettings;

	uint						m_drawFrame{ 0 };
	uint						m_buffersUpdated{ 0 };
	bool						m_dbgInvalidated{ false };
};

struct GRIMBaseRenderer::GPUIndexedBatch
{
	int		next{ -1 };		// next index in buffer pointing to GPUIndexedBatch

	int		indexCount{ 0 };
	int		firstIndex{ 0 };
	int		cmdIdx{ -1 };
};

struct GRIMBaseRenderer::GPULodInfo
{
	int		next{ -1 };			// next index in buffer pointing to GPULodInfo

	int		firstBatch{ -1 };	//  item index in buffer pointing to GPUIndexedBatch
	float	distance{ 0.0f };
};

struct GRIMBaseRenderer::GPULodList
{
	int		firstLodInfo = -1; // item index in buffer pointing to GPULodInfo
};

struct GRIMBaseRenderer::GPUInstanceBound
{
	int		first{ 0 };
	int		last{ 0 };
};

struct GRIMBaseRenderer::IntermediateState
{
	GRIMRenderState&		renderState;
	int						maxNumberOfObjects{ 0 };

	IGPUCommandRecorderPtr	cmdRecorder;
	GPUBufferView			filteredInstanceInfosBuffer;
	GPUBufferView			filteredInstanceCountBuffer;

	// CollectGridBlocks: instance blocks of the visible grid cells (block index, instance count)
	// and the counts of GRIMGridBlocksCount
	Array<maIntVec2>		visibleGridBlocks{ PP_SL };
	int						testedGridCells{ 0 };
	int						visibleGridCells{ 0 };
	int						visibleGridInstances{ 0 };

	// Software only
	Array<GPUInstanceInfo>	instanceInfos{ PP_SL };
	Array<GPUInstanceBound>	drawInstanceBounds{ PP_SL };
};

struct GRIMBaseRenderer::GPUInstanceInfo
{
	static constexpr int ARCHETYPE_BITS = 24;
	static constexpr int LOD_BITS = 8;

	static constexpr int ARCHETYPE_MASK = (1 << ARCHETYPE_BITS) - 1;
	static constexpr int LOD_MASK = (1 << LOD_BITS) - 1;

	int		instanceId;
	int		packedArchetypeId;
};

struct GRIMBaseRenderer::ArchetypeInfo
	: RefCountedObject<ArchetypeInfo, RefCountDefaultPolicy, RefCountedUnsafe>
{
	using VertexBufferArray = FixedArray<GPUBufferView, MAX_VERTEXSTREAM>;
	VertexBufferArray		vertexBuffers;
	GPUBufferView			indexBuffer;
	MeshInstanceFormatRef	meshInstFormat;
	EIndexFormat			indexFormat{ 0 };
	EqString				name;
	int						instanceStreamId{ -1 };
	bool					skinningSupport{ false };
};

struct GRIMBaseRenderer::DrawInfo
{
	ArchetypeInfo::PTR_T	archetypeInfo;
	IMaterialPtr			material;
	EPrimTopology			primTopology{ PRIM_TRIANGLES };
	int						batchIdx{ -1 };
	int						lodNumber{ -1 };
	GRIMArchetype			ownerArchetype{ GRIM_INVALID_ARCHETYPE };
};

class GRIMInstanceDebug
{
public:
	static void 			DrawUI(GRIMBaseRenderer& renderer);
	static GRIMBaseRenderer*	GetInspectedRenderer();
	static GRIMArchetype	GetHighlightArchetype();
	static EqString			GetInstanceDebugText(GRIMBaseRenderer& renderer, int instanceId);
};