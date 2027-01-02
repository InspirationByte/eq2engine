//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: GRIM spatial grid - loose XZ grid of instances in GPU instance blocks
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "ds/function.h"
#include "GrimDefs.h"
#include "GrimSynchronizedPool.h"

// Loose grid on the XZ plane. An instance is in the cell of its bounds center, the cell bounds
// contain the bounds of its instances. Cell 0 holds instances without bounds and is never culled.
// The instances of a cell are in a linked list of instance blocks of GRIM_GRID_INSTANCE_SLOT_COUNT ids.
// Cells and blocks are synchronized with the GPU.
class GRIMSpatialGrid
{
	friend class GRIMInstanceDebug;
public:
	// Cell of the grid, item of the GPU synchronized pool. The first block of the list is the one
	// being filled, all others are full. An empty cell is freed (except cell 0), a free slot has no instances.
	struct Cell
	{
		maBox		bounds;		// grows with the instances until the cell is freed
		int				firstBlock{ -1 };
		int				count{ 0 };
		int				key{ 0 };	// packed cell coordinates
	};
	using CellPool = GRIMSyncrhronizedPool<Cell>;

	// block of the cell instances, item of the GPU synchronized pool
	struct InstanceBlock
	{
		int				instanceIds[GRIM_GRID_INSTANCE_SLOT_COUNT];
		int				next{ -1 };	// next block of the cell
	};
	using InstanceBlockPool = GRIMSyncrhronizedPool<InstanceBlock>;

	enum EInstanceState
	{
		INSTANCE_FREE,			// not in the grid
		INSTANCE_UNBOUNDED,		// in cell 0
		INSTANCE_BOUNDED,		// in the cell of its bounds
	};
	using GetInstanceStateFunc = EqFunction<EInstanceState(int instanceId, maBox& outBounds)>;

	void			Init();
	void			Shutdown();

	// cellSize <= 0 turns the grid off. Applied by Sync.
	void			SetCellSize(float cellSize);
	float			GetCellSize() const { return m_cellSize; }
	bool			IsEnabled() const { return m_cellSize > 0.0f; }

	// thread safe: the instance is placed again by the next Sync
	void			MarkUpdated(int instanceId);
	void			MarkUpdated(ArrayCRef<int> instanceIds);

	// removes all instances and cells
	void			Reset();

	// applies the cell size (all instances 0..numInstances-1 are placed again when it changes),
	// places the marked instances and uploads the changed cells and blocks
	void			Sync(IGPUCommandRecorder* cmdRecorder, int numInstances, const GetInstanceStateFunc& getInstanceState, IGPUBufferPtr& updDataBuffer, IGPUBufferPtr& updIdxsBuffer);

	// valid between Sync calls
	maIntVec2		GetCellCoord(const maVec3& position) const;
	int				FindCell(const maIntVec2& cellCoord) const;		// -1 when the cell has no instances
	float			GetMaxHalfExtent() const { return m_maxHalfExtent; }	// cell bounds leave the cell square by at most this distance

	const CellPool&				GetCells() const { return m_cells; }
	IGPUBufferPtr				GetCellsBuffer() const { return m_cells.GetGPUData().Get<IGPUBuffer>(); }
	const InstanceBlockPool&	GetInstanceBlocks() const { return m_blocks; }
	IGPUBufferPtr				GetInstanceBlocksBuffer() const { return m_blocks.GetGPUData().Get<IGPUBuffer>(); }

protected:
	struct InstanceLocation
	{
		int				cell{ -1 };
		int				block{ -1 };
		int				slot{ -1 };		// index in the block
	};

	int				FindOrAddCell(const maBox& bounds);
	void			Insert(int instanceId, int cellIdx);
	void			Remove(int instanceId);

	Threading::CEqMutex		m_mutex;
	Set<int>				m_updated{ PP_SL };		// guarded by m_mutex
	float					m_pendingCellSize{ 0.0f };	// guarded by m_mutex

	float					m_cellSize{ 0.0f };
	float					m_maxHalfExtent{ 0.0f };	// largest XZ half size of instance bounds, grows until Reset
	CellPool				m_cells{ GRIMResource::BUFFER, "GRIMGridCell", PP_SL };
	Map<int, int>			m_cellMap{ PP_SL };		// packed cell coordinates to cell slot
	Array<InstanceLocation>	m_instances{ PP_SL };
	InstanceBlockPool		m_blocks{ GRIMResource::BUFFER, "GRIMGridInstanceBlock", PP_SL };
};
