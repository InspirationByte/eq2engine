//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2024
//////////////////////////////////////////////////////////////////////////////////
// Description: GPU Instances allocator
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ConVar.h"
#include "materialsystem1/renderers/IShaderAPI.h"
#include "GrimInstanceAllocator.h"

using namespace Threading;

static constexpr int GPU_INSTANCE_INITIAL_POOL_SIZE		= 3072;
static constexpr int GPU_INSTANCE_POOL_SIZE_EXTEND		= 1024;
static constexpr int GPU_INSTANCE_MAX_TEMP_INSTANCES	= 128;

static constexpr int GPU_INSTANCE_BUFFER_USAGE_FLAGS = BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_DST;

static int instGranulatedCapacity(int capacity)
{
	return GRIMBaseSyncrhronizedPool::GetGranulatedCapacity(capacity, GPU_INSTANCE_POOL_SIZE_EXTEND);
}

//---------------------------------------------------------------------
GRIMBaseInstanceAllocator::GRIMBaseInstanceAllocator()
	: m_instances(PP_SL, GPU_INSTANCE_POOL_SIZE_EXTEND)
	, m_freeIndices(PP_SL, GPU_INSTANCE_POOL_SIZE_EXTEND)
{

}

void GRIMBaseInstanceAllocator::Construct()
{
	// alloc default (zero) instance
	m_instances.setNum(1);
	m_syncInstances.resize(1);
	m_updated.insert(0);

	for (GRIMBaseComponentPool* pool : m_componentPools)
	{
		if (!pool)
			continue;

		// alloc default (zero) instance
		pool->InitEmptyItem();
	}
}

void GRIMBaseInstanceAllocator::Initialize(const char* instanceComputeShaderName, int instancesReserve)
{
	PROF_EVENT("GRIM InstanceAllocator Init");

	m_reservedInsts = instancesReserve;
	m_buffersUpdated = 0;

	if (!m_updateRootPipeline)
	{
		m_updateRootPipeline = g_renderAPI->CreateComputePipeline(
			Builder<ComputePipelineDesc>()
			.ShaderName(instanceComputeShaderName)
			.ShaderLayoutId(StringIdConst24("InstRoot"))
			.End()
		);
	}

	if (!m_updateIntPipeline)
	{
		m_updateIntPipeline = g_renderAPI->CreateComputePipeline(
			Builder<ComputePipelineDesc>()
			.ShaderName(instanceComputeShaderName)
			.ShaderLayoutId(StringIdConst24("InstInt"))
			.End()
		);
	}

	m_grid.Init();

	m_instances.reserve(m_reservedInsts);

	for (GRIMBaseComponentPool* pool : m_componentPools)
	{
		if (!pool || pool->IsValid())
			continue;

		pool->Init();
		//data.Reserve(m_reservedInsts);

		ASSERT_MSG(pool->IsValid(), "Failed to create instance update pipeline");
	}
}

void GRIMBaseInstanceAllocator::Shutdown()
{
	FreeAll(true);

	m_updateRootPipeline = nullptr;
	m_updateIntPipeline = nullptr;

	m_updateDataBuffer = nullptr;
	m_updateIdxsBuffer = nullptr;

	m_rootBuffer = nullptr;
	m_archetypesBuffer = nullptr;
	m_groupMaskBuffer = nullptr;
	m_singleInstIndexBuffer = nullptr;
	m_grid.Shutdown();

	for (GRIMBaseComponentPool* pool : m_componentPools)
	{
		if (!pool)
			continue;
		pool->Term();
	}
}

void GRIMBaseInstanceAllocator::FreeAll(bool dealloc, bool reserve)
{
#ifdef ENABLE_GPU_INSTANCE_DEBUG
	m_archetypeNames.clear(dealloc);
#endif
	m_updated.clear(dealloc);
	m_freeIndices.clear(dealloc);
	m_tempInstances.clear(dealloc);
	m_archetypeRefCount.clear(dealloc);
	m_instances.clear(dealloc);

	for (GRIMBaseComponentPool* pool : m_componentPools)
	{
		if (!pool)
			continue;
		pool->Clear(dealloc);
	}

	// alloc default (zero) instance
	m_instances.setNum(1);
	m_syncInstances.resize(1);

	m_updated.insert(0);
	ResetGrid();

	if (reserve)
		m_instances.reserve(m_reservedInsts);

	for (GRIMBaseComponentPool* pool : m_componentPools)
	{
		if (!pool)
			continue;

		// alloc default (zero) instance
		pool->InitEmptyItem();

		//if(reserve)
		//	pool->GetData().Reserve(m_reservedInsts);
	}
}

void GRIMBaseInstanceAllocator::DbgInvalidateAllData()
{
	CScopedWriteLocker m(m_rwLock);
	for(int i = 0; i < m_instances.numElem(); ++i)
	{
		m_instances[i].updateFlags |= Instance::UPD_ALL;
		m_updated.insert(i);
	}
	
	for (GRIMBaseComponentPool* pool : m_componentPools)
	{
		if(!pool)
			continue;
		for(int i = 0; i < pool->NumSlots(); ++i)
			pool->SetUpdated(i);
	}
	m_buffersUpdated = 0;
	ResetGrid();

	ASSERT_MSG(m_syncInstances.numBits() > 0, "Corrupt syncInstances");
}

GPUBufferView GRIMBaseInstanceAllocator::GetSingleInstanceIndexBuffer() const
{
	return GPUBufferView(m_singleInstIndexBuffer, sizeof(int));
}

int	GRIMBaseInstanceAllocator::GetInstanceCount(GRIMArchetype archetypeId) const
{
	CScopedReadLocker m(m_rwLock);
	auto it = m_archetypeRefCount.find(archetypeId);
	if (it.atEnd())
		return 0;
	return *it;
}

GRIMArchetype GRIMBaseInstanceAllocator::GetInstanceArchetypeId(int instanceIdx) const
{
	return m_instances[instanceIdx].archetype;
}

int GRIMBaseInstanceAllocator::GetInstanceGroupMask(int instanceIdx) const
{
	return m_instances[instanceIdx].groupMask;
}

bool GRIMBaseInstanceAllocator::GetInstanceIsSync(int instanceIdx) const
{
	return m_syncInstances[instanceIdx];
}

int GRIMBaseInstanceAllocator::GetInstanceComponentIdx(int instanceIdx, int componentId) const
{
	return m_instances[instanceIdx].root.components[componentId];
}

GRIMInstanceRef	GRIMBaseInstanceAllocator::AllocInstance(GRIMArchetype archetypeId)
{
	const GRIMInstanceRef instanceRef = m_freeIndices.numElem() ? m_freeIndices.popBack() : m_instances.append(Instance{});
	
	if (m_instances.numElem() + 1 > m_syncInstances.numBits())
		m_syncInstances.resize(m_instances.numElem() + 1, true);

	ASSERT_MSG(m_syncInstances.numBits() > 0, "Corrupt syncInstances");

	Instance& inst = m_instances[instanceRef];
	memset(&inst.root.components, 0, sizeof(inst.root.components));
	inst.updateFlags = Instance::UPD_ALL;
	inst.lastSyncArchetype = GRIM_INVALID_ARCHETYPE;
	inst.archetype = archetypeId;

	m_updated.insert(instanceRef);
	m_syncInstances.setFalse(instanceRef);

	// Set of a component marks only a changed value: an instance that keeps the default values
	// or has no grid components is placed in the grid only by this mark
	m_grid.MarkUpdated(instanceRef);

	return instanceRef;
}

int GRIMBaseInstanceAllocator::AllocTempInstance(int archetype)
{
	if (m_tempInstances.numElem() >= GPU_INSTANCE_MAX_TEMP_INSTANCES)
		return -1;

	const GRIMInstanceRef instRef = AllocInstance(archetype);
	m_tempInstances.append(instRef);
	return instRef;
}

// sets batches that are drrawn with particular instance
void GRIMBaseInstanceAllocator::SetArchetype(GRIMInstanceRef instanceRef, GRIMArchetype newArchetype)
{
	if (!m_instances.inRange(instanceRef))
		return;

	{
		CScopedWriteLocker m(m_rwLock);
		MT_WRITE(m_instAccess);

		Instance& inst = m_instances[instanceRef];
		const GRIMArchetype oldArchetype = inst.archetype;
		if (oldArchetype != newArchetype)
		{
			inst.archetype = newArchetype;
			inst.updateFlags |= Instance::UPD_ARCHETYPE;

			m_updated.insert(instanceRef);
			m_syncInstances.setFalse(instanceRef);
		}
	}
}

void GRIMBaseInstanceAllocator::SetGroupMask(GRIMInstanceRef instanceRef, int groupMask)
{
	if (!m_instances.inRange(instanceRef))
		return;

	{
		CScopedWriteLocker m(m_rwLock);
		MT_WRITE(m_instAccess);

		Instance& inst = m_instances[instanceRef];
		if(inst.groupMask != groupMask)
		{
			inst.groupMask = groupMask;
			inst.updateFlags |= Instance::UPD_GROUPMASK;

			m_updated.insert(instanceRef);
			m_syncInstances.setFalse(instanceRef);
		}
	}
}

// destroys instance and it's components
void GRIMBaseInstanceAllocator::FreeInstance(GRIMInstanceRef instanceRef)
{
	if (!m_instances.inRange(instanceRef))
		return;

	FreeInstances(ArrayCRef<GRIMInstanceRef>(&instanceRef, 1));
}

void GRIMBaseInstanceAllocator::FreeInstances(ArrayCRef<GRIMInstanceRef> instanceRefs)
{
	CScopedWriteLocker m(m_rwLock);
	MT_WRITE(m_instAccess);

	for (int i = 0; i < GRIM_INSTANCE_MAX_COMPONENTS; ++i)
	{
		m_freeComponents.clear();
		for (const GRIMInstanceRef instanceRef : instanceRefs)
		{
			// skip invalid or defaults
			uint32& component = m_instances[instanceRef].root.components[i];
			if (component != 0 && component != COM_UINT_MAX)
				m_freeComponents.append(component);

			// invalidate ID
			component = COM_UINT_MAX;
		}

		if (m_freeComponents.numElem())
			m_componentPools[i]->RemoveItems(m_freeComponents);
	}

	// update roots and archetypes
	for (const GRIMInstanceRef instanceRef : instanceRefs)
	{
		Instance& inst = m_instances[instanceRef];
		inst.archetype = GRIM_INVALID_ARCHETYPE;
		inst.updateFlags |= Instance::UPD_ARCHETYPE;

		m_freeIndices.append(instanceRef);
		m_updated.insert(instanceRef);
		m_syncInstances.setFalse(instanceRef);
	}
	m_grid.MarkUpdated(instanceRefs);
}

void GRIMBaseInstanceAllocator::SyncInstances(IGPUCommandRecorder* cmdRecorder)
{
	PROF_EVENT_F();

	bool buffersUpdatedThisFrame = false;
	{
		CScopedWriteLocker m(m_rwLock);
		MT_WRITE(m_instAccess);
		ASSERT_MSG(m_syncInstances.numBits() > 0, "Corrupt syncInstances");
		const int oldBufferElems = m_rootBuffer ? m_rootBuffer->GetSize() / sizeof(InstRoot) : 0;

		// update instance root buffer
		// TODO: instead of re-creating buffer, create new separate buffer with it's instance pools
		if (!m_rootBuffer || m_instances.numElem() > oldBufferElems)
		{
			// alloc (or re-create) new buffer and upload entire data
			const int allocInstBufferElems = maMax(instGranulatedCapacity(m_instances.numElem()), GPU_INSTANCE_INITIAL_POOL_SIZE);

			// update roots, bloody roots
			{
				IGPUBufferPtr sourceBuffer = m_rootBuffer;
				m_rootBuffer = g_renderAPI->CreateBuffer(BufferInfo(sizeof(InstRoot), allocInstBufferElems), GPU_INSTANCE_BUFFER_USAGE_FLAGS | BUFFERUSAGE_COPY_SRC, "InstRoot");

				if (oldBufferElems > 0)
					cmdRecorder->CopyBufferToBuffer(sourceBuffer, 0, m_rootBuffer, 0, oldBufferElems * sizeof(InstRoot));
			}

			// update archetypes
			{
				IGPUBufferPtr sourceBuffer = m_archetypesBuffer;
				m_archetypesBuffer = g_renderAPI->CreateBuffer(BufferInfo(sizeof(GRIMArchetype), allocInstBufferElems), GPU_INSTANCE_BUFFER_USAGE_FLAGS | BUFFERUSAGE_COPY_SRC, "GRIMArchetype");

				if (oldBufferElems > 0)
					cmdRecorder->CopyBufferToBuffer(sourceBuffer, 0, m_archetypesBuffer, 0, oldBufferElems * sizeof(GRIMArchetype));
			}

			// update groupMask
			{
				IGPUBufferPtr sourceBuffer = m_groupMaskBuffer;
				m_groupMaskBuffer = g_renderAPI->CreateBuffer(BufferInfo(sizeof(int), allocInstBufferElems), GPU_INSTANCE_BUFFER_USAGE_FLAGS | BUFFERUSAGE_COPY_SRC, "InstGroupMask");

				if (oldBufferElems > 0)
					cmdRecorder->CopyBufferToBuffer(sourceBuffer, 0, m_groupMaskBuffer, 0, oldBufferElems * sizeof(int));
			}

			// update single instances idxs
			{
				Array<int>& elementIds = m_instSyncArchetypes;
				elementIds.reserve(allocInstBufferElems + 1);
				elementIds.clear();
				elementIds.append(allocInstBufferElems);
				for (int i = 0; i < allocInstBufferElems; ++i)
					elementIds.append(i);

				m_singleInstIndexBuffer = g_renderAPI->CreateBuffer(BufferInfo(sizeof(int), elementIds.numElem()), BUFFERUSAGE_VERTEX | GPU_INSTANCE_BUFFER_USAGE_FLAGS, "InstIds");
				cmdRecorder->WriteBuffer(m_singleInstIndexBuffer, elementIds.ptr(), sizeof(elementIds[0]) * elementIds.numElem(), 0);

				elementIds.clear();
			}
			buffersUpdatedThisFrame = true;
		}

		if (m_updated.size())
		{
			m_instSyncArchetypes.reserve(m_updated.size() + 1);
			m_instSyncRoots.reserve(m_updated.size() + 1);
			m_instSyncGroupMask.reserve(m_updated.size() + 1);

			m_instSyncArchetypes.clear();
			m_instSyncRoots.clear();
			m_instSyncGroupMask.clear();

			m_instSyncArchetypes.append(0);
			m_instSyncRoots.append(0);
			m_instSyncGroupMask.append(0);

			for (auto it = m_updated.begin(); !it.atEnd(); ++it)
			{
				const int instanceIdx = it.key();
				Instance& inst = m_instances[instanceIdx];

				const int updateFlags = inst.updateFlags;
				if(updateFlags & Instance::UPD_ARCHETYPE)
				{
					m_instSyncArchetypes.append(instanceIdx);

					// deref old and ref new archetype
					if (inst.lastSyncArchetype != GRIM_INVALID_ARCHETYPE)
						--m_archetypeRefCount[inst.lastSyncArchetype];

					if (inst.archetype != GRIM_INVALID_ARCHETYPE)
						++m_archetypeRefCount[inst.archetype];

					inst.lastSyncArchetype = inst.archetype;
				}

				if (updateFlags & Instance::UPD_ROOT)
					m_instSyncRoots.append(instanceIdx);

				if (updateFlags & Instance::UPD_GROUPMASK)
					m_instSyncGroupMask.append(instanceIdx);

				inst.updateFlags = 0;
				ASSERT_MSG(m_syncInstances.numBits() > 0, "Corrupt syncInstances");
				m_syncInstances.setTrue(instanceIdx);
			}

			const ubyte* srcAddr = reinterpret_cast<const ubyte*>(m_instances.ptr());
			const ubyte* rootSrcAddr = srcAddr + offsetOf(Instance, root);
			const ubyte* archetypesSrcAddr = srcAddr + offsetOf(Instance, archetype);
			const ubyte* groupMaskSrcAddr = srcAddr + offsetOf(Instance, groupMask);

			auto UpdateInstanceItems = [this, cmdRecorder](IGPUComputePipeline* pipeline, IGPUBuffer* targetBuffer, ArrayCRef<int> itemIds, const ubyte* items, int itemSize) {
				const int idxsCount = itemIds.numElem()-1;
				if (idxsCount <= 0)
					return;

				const BufferInfo reqIdxsBufferInfo(sizeof(itemIds[0]), itemIds.numElem());

				if (!m_updateIdxsBuffer || m_updateIdxsBuffer->GetSize() < reqIdxsBufferInfo.GetBufferSize())
					m_updateIdxsBuffer = g_renderAPI->CreateBuffer(BufferInfo(sizeof(itemIds[0]), itemIds.numElem()), GPU_INSTANCE_BUFFER_USAGE_FLAGS, "InstUpdIdxs");
				
				cmdRecorder->WriteBuffer(m_updateIdxsBuffer, itemIds.ptr(), sizeof(itemIds[0]) * itemIds.numElem(), 0);

				GRIMResource targetBufferResource(GRIMResource::BUFFER);
				targetBufferResource.Set(targetBuffer);

				GRIMBaseSyncrhronizedPool::PrepareDataBuffer(cmdRecorder, itemIds, items, sizeof(Instance), itemSize, m_updateDataBuffer);
				GRIMBaseSyncrhronizedPool::RunUpdatePipeline(cmdRecorder, pipeline, m_updateIdxsBuffer, idxsCount, m_updateDataBuffer, targetBufferResource);
			};

			// update roots
			m_instSyncRoots[0] = m_instSyncRoots.numElem()-1;
			UpdateInstanceItems(m_updateRootPipeline, m_rootBuffer, m_instSyncRoots, rootSrcAddr, sizeof(InstRoot));

			// update archetypes data
			m_instSyncArchetypes[0] = m_instSyncArchetypes.numElem()-1;
			UpdateInstanceItems(m_updateIntPipeline, m_archetypesBuffer, m_instSyncArchetypes, archetypesSrcAddr, sizeof(GRIMArchetype));

			// update groupMask
			m_instSyncGroupMask[0] = m_instSyncGroupMask.numElem()-1;
			UpdateInstanceItems(m_updateIntPipeline, m_groupMaskBuffer, m_instSyncGroupMask, groupMaskSrcAddr, sizeof(int));
		}
		m_updated.clear();
	}

	// update instance components buffers
	for (GRIMBaseComponentPool* pool : m_componentPools)
	{
		if (!pool)
			continue;
		
		if(pool->Sync(cmdRecorder, m_updateDataBuffer, m_updateIdxsBuffer))
			buffersUpdatedThisFrame = true;
	}

	FreeInstances(m_tempInstances);
	m_tempInstances.clear();

	// the draw reads the slots of the GPU buffers, instances can be added while it runs
	m_syncedSlotsCount = m_instances.numElem();

	if(buffersUpdatedThisFrame)
		++m_buffersUpdated;
}

//-------------------------------------------------------------------------------------------------
// Spatial grid

void GRIMBaseInstanceAllocator::SyncGrid(IGPUCommandRecorder* cmdRecorder, const GetInstanceBoundsFunc& getBounds, IGPUBufferPtr& updDataBuffer, IGPUBufferPtr& updIdxsBuffer)
{
	PROF_EVENT_F();

	// instances are not allocated or freed while the grid reads them
	CScopedReadLocker m(m_rwLock);
	MT_READ(m_instAccess);
	m_grid.Sync(cmdRecorder, m_instances.numElem(), [&](int instanceIdx, maBox& outBounds) {
		// instance 0 is the default one and is never drawn, FreeInstance invalidates all components
		if (instanceIdx == 0 || m_instances[instanceIdx].root.components[0] == COM_UINT_MAX)
			return GRIMSpatialGrid::INSTANCE_FREE;
		return getBounds(instanceIdx, outBounds) ? GRIMSpatialGrid::INSTANCE_BOUNDED : GRIMSpatialGrid::INSTANCE_UNBOUNDED;
	}, updDataBuffer, updIdxsBuffer);
}

void GRIMBaseInstanceAllocator::ResetGrid()
{
	m_grid.Reset();

	// instance 0 is the default one
	for (int i = 1; i < m_instances.numElem(); ++i)
		m_grid.MarkUpdated(i);
}
