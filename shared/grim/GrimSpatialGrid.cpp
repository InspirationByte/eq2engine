//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: GRIM spatial grid - loose XZ grid of instances in GPU instance blocks
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "materialsystem1/renderers/IShaderAPI.h"
#include "GrimSpatialGrid.h"

using namespace Threading;

static constexpr int GRIM_GRID_BLOCKS_INITIAL	= 64;
static constexpr int GRIM_GRID_BLOCKS_EXTEND	= 64;
static constexpr int GRIM_GRID_CELLS_INITIAL	= 256;
static constexpr int GRIM_GRID_CELLS_EXTEND		= 256;

// must match GRIMGridCell of instance_defs.h
static_assert(sizeof(GRIMSpatialGrid::Cell) == sizeof(float) * 6 + sizeof(int) * 3, "GRIMGridCell layout");

static int GridCellKey(const maIntVec2& cellCoord)
{
	return static_cast<int>((static_cast<uint>(cellCoord.x) & 0xffff) | (static_cast<uint>(cellCoord.y) << 16));
}

void GRIMSpatialGrid::Init()
{
	if (m_blocks.IsValid())
		return;

	m_cells.InitBuffer(0, GRIM_GRID_CELLS_INITIAL, GRIM_GRID_CELLS_EXTEND);
	m_cells.SetPipeline(g_renderAPI->CreateComputePipeline(
		Builder<ComputePipelineDesc>()
		.ShaderName(GRIM_SHADERNAME_PREPARE_INSTANCE_POOLS)
		.ShaderLayoutId(StringId24(m_cells.GetName()))
		.End()
	));

	m_blocks.InitBuffer(0, GRIM_GRID_BLOCKS_INITIAL, GRIM_GRID_BLOCKS_EXTEND);
	m_blocks.SetPipeline(g_renderAPI->CreateComputePipeline(
		Builder<ComputePipelineDesc>()
		.ShaderName(GRIM_SHADERNAME_PREPARE_INSTANCE_POOLS)
		.ShaderLayoutId(StringId24(m_blocks.GetName()))
		.End()
	));
}

void GRIMSpatialGrid::Shutdown()
{
	m_cells.Clear(true);
	m_cells.SetPipeline(nullptr);
	m_cellMap.clear(true);
	m_instances.clear(true);
	m_blocks.Clear(true);
	m_blocks.SetPipeline(nullptr);

	CScopedMutex m(m_mutex);
	m_updated.clear(true);
}

void GRIMSpatialGrid::SetCellSize(float cellSize)
{
	CScopedMutex m(m_mutex);
	m_pendingCellSize = maMax(cellSize, 0.0f);
}

void GRIMSpatialGrid::MarkUpdated(int instanceId)
{
	MarkUpdated(ArrayCRef<int>(&instanceId, 1));
}

void GRIMSpatialGrid::MarkUpdated(ArrayCRef<int> instanceIds)
{
	// the cell size changes only in Sync, which also places every instance when the grid is turned on
	if (!IsEnabled())
		return;

	CScopedMutex m(m_mutex);
	for (const int instanceId : instanceIds)
		m_updated.insert(instanceId);
}

void GRIMSpatialGrid::Reset()
{
	m_cells.Clear(!IsEnabled());
	m_cellMap.clear();
	m_instances.clear();
	m_maxHalfExtent = 0.0f;
	m_blocks.Clear(!IsEnabled());

	{
		CScopedMutex m(m_mutex);
		m_updated.clear();
	}

	if (IsEnabled())
		m_cells.Add(Cell{});	// cell 0: instances without bounds
}

maIntVec2 GRIMSpatialGrid::GetCellCoord(const maVec3& position) const
{
	const float invCellSize = 1.0f / m_cellSize;
	return maIntVec2(
		maClamp(static_cast<int>(maFloor(position.x * invCellSize)), SHRT_MIN, SHRT_MAX),
		maClamp(static_cast<int>(maFloor(position.z * invCellSize)), SHRT_MIN, SHRT_MAX));
}

int GRIMSpatialGrid::FindCell(const maIntVec2& cellCoord) const
{
	auto it = m_cellMap.find(GridCellKey(cellCoord));
	return it.atEnd() ? -1 : *it;
}

int GRIMSpatialGrid::FindOrAddCell(const maBox& bounds)
{
	const maVec3 center = bounds.GetCenter();
	if (!isfinite(center.x) || !isfinite(center.z))
		return 0;

	const int cellKey = GridCellKey(GetCellCoord(center));

	auto it = m_cellMap.find(cellKey);
	if (!it.atEnd())
		return *it;

	Cell newCell;
	newCell.key = cellKey;

	const int cellIdx = m_cells.Add(newCell);
	m_cellMap.insert(cellKey, cellIdx);
	return cellIdx;
}

void GRIMSpatialGrid::Insert(int instanceId, int cellIdx)
{
	Cell& cell = m_cells[cellIdx];

	// a new block is the first one of the list
	const int slot = cell.count % GRIM_GRID_INSTANCE_SLOT_COUNT;
	if (slot == 0)
	{
		InstanceBlock newBlock;
		newBlock.next = cell.firstBlock;
		cell.firstBlock = m_blocks.Add(newBlock);
	}

	const int block = cell.firstBlock;
	m_blocks[block].instanceIds[slot] = instanceId;
	m_blocks.SetUpdated(block);
	++cell.count;
	m_cells.SetUpdated(cellIdx);

	InstanceLocation& location = m_instances[instanceId];
	location.cell = cellIdx;
	location.block = block;
	location.slot = slot;
}

void GRIMSpatialGrid::Remove(int instanceId)
{
	InstanceLocation& location = m_instances[instanceId];
	Cell& cell = m_cells[location.cell];

	// the last instance of the cell (in the first block) takes the slot
	const int lastBlock = cell.firstBlock;
	const int lastSlot = (cell.count - 1) % GRIM_GRID_INSTANCE_SLOT_COUNT;
	if (lastBlock != location.block || lastSlot != location.slot)
	{
		const int movedInstanceId = m_blocks[lastBlock].instanceIds[lastSlot];
		m_blocks[location.block].instanceIds[location.slot] = movedInstanceId;
		m_blocks.SetUpdated(location.block);

		InstanceLocation& movedLocation = m_instances[movedInstanceId];
		movedLocation.block = location.block;
		movedLocation.slot = location.slot;
	}

	--cell.count;
	if (lastSlot == 0)
	{
		cell.firstBlock = m_blocks[lastBlock].next;
		m_blocks.Remove(lastBlock);
	}

	// a freed cell is uploaded empty, the GPU walks all cell slots
	m_cells.SetUpdated(location.cell);

	// open world: free the empty cell, its slot is taken by the next new cell
	if (cell.count == 0 && location.cell > 0)
	{
		m_cellMap.remove(cell.key);
		m_cells.Remove(location.cell);
	}

	location = InstanceLocation{};
}

void GRIMSpatialGrid::Sync(IGPUCommandRecorder* cmdRecorder, int numInstances, const GetInstanceStateFunc& getInstanceState, IGPUBufferPtr& updDataBuffer, IGPUBufferPtr& updIdxsBuffer)
{
	PROF_EVENT_F();

	// marks are taken at once, MarkUpdated is not blocked while the instances are placed
	thread_local Array<int> updated(PP_SL);
	updated.clear();
	float pendingCellSize;
	{
		CScopedMutex m(m_mutex);
		pendingCellSize = m_pendingCellSize;
		updated.reserve(m_updated.size());
		for (auto it = m_updated.begin(); !it.atEnd(); ++it)
			updated.append(it.key());
		m_updated.clear();
	}

	if (pendingCellSize != m_cellSize)
	{
		m_cellSize = pendingCellSize;
		Reset();

		updated.clear();
		for (int i = 0; i < numInstances && IsEnabled(); ++i)
			updated.append(i);
	}

	if (!IsEnabled())
		return;

	for (const int instanceId : updated)
	{
		if (instanceId >= m_instances.numElem())
			m_instances.setNum(instanceId + 1);

		maBox bounds;
		int newCellIdx = -1;
		switch (getInstanceState(instanceId, bounds))
		{
		case INSTANCE_UNBOUNDED:
			newCellIdx = 0;
			break;
		case INSTANCE_BOUNDED:
			newCellIdx = FindOrAddCell(bounds);
			break;
		default:
			break;
		}

		const int oldCellIdx = m_instances[instanceId].cell;
		if (newCellIdx != oldCellIdx)
		{
			if (oldCellIdx != -1)
				Remove(instanceId);

			if (newCellIdx != -1)
				Insert(instanceId, newCellIdx);
		}

		// cell bounds only grow until the cell is empty, so they stay conservative
		if (newCellIdx > 0)
		{
			m_cells[newCellIdx].bounds.Merge(bounds);
			m_cells.SetUpdated(newCellIdx);

			// the center is in the cell, so the bounds leave its square by at most the half size
			const maVec3 halfSize = bounds.GetSize() * 0.5f;
			m_maxHalfExtent = maMax(m_maxHalfExtent, maMax(halfSize.x, halfSize.z));
		}
	}

	m_cells.Sync(cmdRecorder, GRIMLock::EmptyLock, updDataBuffer, updIdxsBuffer);
	if (m_blocks.NumSlots() > 0)
		m_blocks.Sync(cmdRecorder, GRIMLock::EmptyLock, updDataBuffer, updIdxsBuffer);
}
