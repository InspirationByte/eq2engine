//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2024
//////////////////////////////////////////////////////////////////////////////////
// Description: GRIM - GPU-driven Rendering and Instance Manager
//////////////////////////////////////////////////////////////////////////////////

#include <imgui.h>
#include "core/core_common.h"
#include "core/ConVar.h"
#include "core/IFileSystem.h"

#include "ds/SlottedArray.h"

#include "studio/StudioGeom.h"
#include "studio/StudioCache.h"
#include "render/IDebugOverlay.h"
#include "utils/SpiralIterator.h"
#include "imgui_backend/imgui_scale.h"
#include "GrimBaseRenderer.h"
#include "GrimInstanceAllocator.h"
#include "materialsystem1/IMaterialSystem.h"

using namespace Threading;

DECLARE_CVAR(grim_softwareMode, "0", "Cull instances on the CPU, the draw does not wait for the GPU culling results", CV_ARCHIVE);
DECLARE_CVAR(grim_dbgOnlyMaterial, "", nullptr, CV_CHEAT);
DECLARE_CVAR(grim_dbgLogArchetypes, "0", nullptr, CV_CHEAT);
DECLARE_CVAR(grim_dbgValidate, "0", nullptr, CV_CHEAT);
DECLARE_CVAR(grim_dbgMultiDrawOff, "0", "Draw every indirect command separately even if multi-draw is supported", CV_CHEAT);

static constexpr char SHADERNAME_FILTER_INSTANCES[] = "InstanceFilter";
static constexpr char SHADERNAME_CULL_INSTANCES[] = "InstancesCull";
static constexpr char SHADERNAME_CALC_INSTANCE_BOUNDS[] = "InstanceCalcBounds";
static constexpr char SHADERNAME_PREPARE_INDIRECT_INSTANCES[] = "InstancePrepareDrawIndirect";

// GRIMGridBlocksCount of instance_defs.h, also the head of the draw invocations readback
static constexpr int GRIM_GRID_BLOCKS_COUNT_SIZE = sizeof(int) * 8;



DEFINE_SHADER_NOFACTORY(InstanceFilter)
DEFINE_SHADER_NOFACTORY(InstancesCull)
DEFINE_SHADER_NOFACTORY(InstanceCalcBounds)
DEFINE_SHADER_NOFACTORY(InstancePrepareDrawIndirect)
DEFINE_SHADER_NOFACTORY(InstancePreparePools)

static CEqMutex s_grimRendererMutex;

GRIMBaseRenderer::GRIMBaseRenderer(GRIMBaseInstanceAllocator& allocator)
	: m_instAllocator(allocator)
{
}

void GRIMBaseRenderer::Init()
{
	PROF_EVENT("GRIM Init");

	m_buffersUpdated = 0;

	m_filterInstancesPipeline = g_renderAPI->CreateComputePipeline(
		Builder<ComputePipelineDesc>()
		.ShaderName(SHADERNAME_FILTER_INSTANCES)
		.ShaderLayoutId(StringIdConst24("Filter"))
		.End()
	);

	m_filterGridInstancesPipeline = g_renderAPI->CreateComputePipeline(
		Builder<ComputePipelineDesc>()
		.ShaderName(SHADERNAME_FILTER_INSTANCES)
		.ShaderLayoutId(StringIdConst24("FilterGrid"))
		.End()
	);

	m_filterCalcWorkGroupsPipeline = g_renderAPI->CreateComputePipeline(
		Builder<ComputePipelineDesc>()
		.ShaderName(SHADERNAME_FILTER_INSTANCES)
		.ShaderLayoutId(StringIdConst24("CalcWorkGroups"))
		.End()
	);

	m_cullInstancesPipeline = g_renderAPI->CreateComputePipeline(
		Builder<ComputePipelineDesc>()
		.ShaderName(SHADERNAME_CULL_INSTANCES)
		.End()
		, m_cullInstancesBindingLayout);

	{
		m_initBoundsPipeline = g_renderAPI->CreateComputePipeline(
			Builder<ComputePipelineDesc>()
			.ShaderName(SHADERNAME_CALC_INSTANCE_BOUNDS)
			.ShaderLayoutId(StringIdConst24("InitBounds"))
			.End()
		);

		m_fillInstanceIdsPipeline = g_renderAPI->CreateComputePipeline(
			Builder<ComputePipelineDesc>()
			.ShaderName(SHADERNAME_CALC_INSTANCE_BOUNDS)
			.ShaderLayoutId(StringIdConst24("FillInstanceIds"))
			.End()
		);
	}

	m_prepareDrawIndirectPipeline = g_renderAPI->CreateComputePipeline(
		Builder<ComputePipelineDesc>()
		.ShaderName(SHADERNAME_PREPARE_INDIRECT_INSTANCES)
		.End()
	);

	m_drawBatchs.SetPipeline(g_renderAPI->CreateComputePipeline(
		Builder<ComputePipelineDesc>()
		.ShaderName(GRIM_SHADERNAME_PREPARE_INSTANCE_POOLS)
		.ShaderLayoutId(StringId24(m_drawBatchs.GetName()))
		.End()
	));
	m_drawLodInfos.SetPipeline(g_renderAPI->CreateComputePipeline(
		Builder<ComputePipelineDesc>()
		.ShaderName(GRIM_SHADERNAME_PREPARE_INSTANCE_POOLS)
		.ShaderLayoutId(StringId24(m_drawLodInfos.GetName()))
		.End()
	));
	m_drawLodsList.SetPipeline(g_renderAPI->CreateComputePipeline(
		Builder<ComputePipelineDesc>()
		.ShaderName(GRIM_SHADERNAME_PREPARE_INSTANCE_POOLS)
		.ShaderLayoutId(StringId24(m_drawLodsList.GetName()))
		.End()
	));
}

void GRIMBaseRenderer::Shutdown()
{
#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	m_dbgHiddenArchetypes.clear();
#endif
	m_pendingArchetypes.clear(true);
	m_pendingDeletion.clear(true);
	m_drawInfos.clear(true);
	m_drawInfoFreeRanges.clear(true);
	m_numDrawInfos = 0;

	m_drawBatchs.Clear(true);
	m_drawLodInfos.Clear(true);
	m_drawLodsList.Clear(true);

	m_drawBatchs.SetPipeline(nullptr);
	m_drawLodInfos.SetPipeline(nullptr);
	m_drawLodsList.SetPipeline(nullptr);

	m_updDataBuffer = nullptr;
	m_updIdxsBuffer = nullptr;

	m_filterInstancesPipeline = nullptr;
	m_filterGridInstancesPipeline = nullptr;
	m_filterCalcWorkGroupsPipeline = nullptr;
	m_cullInstancesPipeline = nullptr;
	m_cullInstancesBindingLayout = nullptr;
	m_initBoundsPipeline = nullptr;
	m_fillInstanceIdsPipeline = nullptr;
	m_prepareDrawIndirectPipeline = nullptr;
	
	m_cullBindGroup0 = nullptr;
	m_updateBindGroup0 = nullptr;
}

GRIMArchetype GRIMBaseRenderer::AllocArchetypeSlot()
{
	// the software cull of other threads reads the list
	CScopedWriteLocker m(m_instAllocator.m_rwLock);
	MT_WRITE(m_instAllocator.m_instAccess);
	return m_drawLodsList.Add(GPULodList{});
}

GRIMArchetype GRIMBaseRenderer::CreateStudioDrawArchetype(const CEqStudioGeom* geom, IVertexFormat* vertFormat, uint bodyGroupFlags, int skinIdx, ArrayCRef<GPUBufferView> extraVertexBuffers, uint extraLayoutBits)
{
	ASSERT(bodyGroupFlags != 0);
	ASSERT(vertFormat);

	CScopedMutex m(s_grimRendererMutex);

	PendingDesc& pending = m_pendingArchetypes.append();
	pending.egfDesc.geom = geom;
	pending.egfDesc.vertFormat = vertFormat;
	pending.egfDesc.bodyGroupFlags = bodyGroupFlags;
	pending.egfDesc.skinIdx = skinIdx;
	pending.extraVertexBuffers.append(extraVertexBuffers.ptr(), extraVertexBuffers.numElem());
	pending.extraLayoutBits = extraLayoutBits;	
	pending.type = PendingDesc::TYPE_STUDIO;
	pending.slot = AllocArchetypeSlot();

	return pending.slot;
}

GRIMArchetype GRIMBaseRenderer::CreateDrawArchetype(const GRIMArchetypeDesc& desc)
{
	bool hasVertBuffers = false;
	for (const GPUBufferView& vertBuffer : desc.vertexBuffers)
		hasVertBuffers = hasVertBuffers || vertBuffer;
	ASSERT_MSG(hasVertBuffers, "Cannot create archetype when no vertex buffers specified");
	if (!hasVertBuffers)
		return GRIM_INVALID_ARCHETYPE;

	ASSERT_MSG(desc.lods.numElem() <= GRIM_MAX_INSTANCE_LODS, "Too many lods (%d), max is %d", desc.lods.numElem(), GRIM_MAX_INSTANCE_LODS);

	CScopedMutex m(s_grimRendererMutex);

	PendingDesc& pending = m_pendingArchetypes.append();
	pending.desc = desc;
	pending.type = PendingDesc::TYPE_GRIM;
	pending.slot = AllocArchetypeSlot();

	return pending.slot;
}

void GRIMBaseRenderer::UpdateDrawArchetype(GRIMArchetype id, const GRIMArchetypeDesc& desc)
{
	bool hasVertBuffers = false;
	for (const GPUBufferView& vertBuffer : desc.vertexBuffers)
		hasVertBuffers = hasVertBuffers || vertBuffer;
	ASSERT_MSG(hasVertBuffers, "Cannot create archetype when no vertex buffers specified");
	if (!hasVertBuffers)
		return;

	ASSERT_MSG(desc.lods.numElem() <= GRIM_MAX_INSTANCE_LODS, "Too many lods (%d), max is %d", desc.lods.numElem(), GRIM_MAX_INSTANCE_LODS);

	CScopedMutex m(s_grimRendererMutex);

	PendingDesc& pending = m_pendingArchetypes.append();
	pending.desc = desc;
	pending.type = PendingDesc::TYPE_GRIM;
	pending.slot = id;
	pending.isUpdate = true;
}

void GRIMBaseRenderer::InitDrawArchetype(GRIMArchetype slot, const CEqStudioGeom* geom, IVertexFormat* vertFormat, uint bodyGroupFlags, int skinIdx, ArrayCRef<GPUBufferView> extraVertexBuffers, uint extraLayoutBits)
{
	EGF_LOADING_CRITICAL_SECTION(geom);

	bool isSlotTaken = false;
	{
		CScopedMutex m(s_grimRendererMutex);
		isSlotTaken = m_drawLodsList(slot);
	}

	if (isSlotTaken)
	{
		// first we need to drop data of this archetype
		DestroyArchetypeData(slot);
	}

	FixedArray<GPUBufferView, MAX_VERTEXSTREAM> vertexBuffers;

	MeshInstanceFormatRef instFormat = vertFormat;
	instFormat.usedLayoutBits = 0;
	int instanceStreamId = -1;

	uint usedEGFVertexStreams = 0;
	bool skinningSupport = false;
	for (int i = 0; i < instFormat.layout.numElem(); ++i)
	{
		const VertexLayoutDesc& layoutDesc = instFormat.layout[i];

		if (layoutDesc.userId & EGFHwVertex::EGF_FLAG)
		{
			const EGFHwVertex::VertexStreamId vertStreamId = static_cast<EGFHwVertex::VertexStreamId>(layoutDesc.userId & EGFHwVertex::EGF_MASK);
			const GPUBufferView& vertBuffer = geom->GetVertexBuffer(vertStreamId);
			if(vertBuffer && (usedEGFVertexStreams & (1 << vertStreamId)) == 0)
			{
				usedEGFVertexStreams |= (1 << vertStreamId);
				vertexBuffers.append(vertBuffer);

				instFormat.usedLayoutBits |= (1 << i);
				if (vertStreamId == EGFHwVertex::VERT_BONEWEIGHT)
					skinningSupport = true;
			}
		}

		if (instanceStreamId == -1 && layoutDesc.stepMode == VERTEX_STEPMODE_INSTANCE)
		{
			ASSERT_MSG((instFormat.usedLayoutBits & (1 << i)) == 0, "Instance layout id is not valid");
			instFormat.usedLayoutBits |= (1 << i);

			instanceStreamId = vertexBuffers.numElem();
			vertexBuffers.append(GPUBufferView{});
		}
	}

	ASSERT_MSG(instanceStreamId != -1, "Vertex format %s is not configured for instanced rendering", vertFormat->GetName());
	vertexBuffers.append(extraVertexBuffers.ptr(), extraVertexBuffers.numElem());
	instFormat.usedLayoutBits |= extraLayoutBits;

	// TODO: multiple material groups require new archetype
	// also body groups are really are different archetypes for EGF
	ArrayCRef<IMaterialPtr> materials = geom->GetMaterials(skinIdx);
	ArrayCRef<CEqStudioGeom::HWGeomRef> geomRefs = geom->GetHwGeomRefs();
	const studioHdr_t& studio = geom->GetStudioHdr();

	ArchetypeInfo::PTR_T archetypeInfo = CRefPtr_new(ArchetypeInfo);
	archetypeInfo->name = EqString::Format("%s_b%d_m%d", geom->GetName(), bodyGroupFlags, skinIdx);
	archetypeInfo->indexFormat = (EIndexFormat)geom->GetIndexFormat();
	archetypeInfo->meshInstFormat = instFormat;
	archetypeInfo->vertexBuffers.append(vertexBuffers);
	archetypeInfo->instanceStreamId = instanceStreamId;
	archetypeInfo->indexBuffer = geom->GetIndexBuffer();
	archetypeInfo->skinningSupport = skinningSupport;

	if (grim_dbgLogArchetypes.GetBool())
		MsgInfo("GRIM: creating archetype %d (%s)\n", slot, archetypeInfo->name.ToCString());

	Array<DrawInfo> drawInfos(PP_SL);

	int prevLod = -1;
	int numLods = 0;
	auto addLodInfo = [&](const GPULodInfo& drawLodInfo) {
		const int newLod = m_drawLodInfos.Add(drawLodInfo);
		if(prevLod != -1)
		{
			m_drawLodInfos[prevLod].next = newLod;
			m_drawLodInfos.SetUpdated(prevLod);
		}
		else
		{
			CScopedMutex m(s_grimRendererMutex);
			m_drawLodsList[slot].firstLodInfo = newLod;
			m_drawLodsList.SetUpdated(slot);
		}
		prevLod = newLod;
		++numLods;
	};

	for (int i = 0; i < studio.numLodParams; i++)
	{
		const studioLodParams_t* lodParam = studio.pLodParams(i);
		GPULodInfo drawLodInfo;
		drawLodInfo.distance = lodParam->distance;

		bool hasBodyGroups = false;
		int prevBatch = -1;
		for (int j = 0; j < studio.numBodyGroups; ++j)
		{
			if (!(bodyGroupFlags & (1 << j)))
				continue;

			const int bodyGroupLodIndex = studio.pBodyGroups(j)->lodModelIndex;
			const studioLodModel_t* lodModel = studio.pLodModel(bodyGroupLodIndex);
	
			int bodyGroupLOD = i;
			uint8 modelDescId = EGF_INVALID_IDX;
			do
			{
				modelDescId = lodModel->meshIndexes[bodyGroupLOD--];
			} while (modelDescId == EGF_INVALID_IDX && bodyGroupLOD >= 0);
	
			if (modelDescId == EGF_INVALID_IDX)
				continue;
	
			const studioMeshGroupDesc_t* modDesc = studio.pMeshGroupDesc(modelDescId);
			for (int k = 0; k < modDesc->numMeshes; ++k)
			{
				const CEqStudioGeom::HWGeomRef::MeshRef& meshRef = geomRefs[modelDescId].meshRefs[k];
				const IMaterialPtr material = materials[meshRef.materialIdx];
				if (material->GetFlags() & MATERIAL_FLAG_INVISIBLE)
					continue;
	
				GPUIndexedBatch drawBatch;
				drawBatch.firstIndex = meshRef.firstIndex;
				drawBatch.indexCount = meshRef.indexCount;

				const int newBatch = m_drawBatchs.Add(drawBatch);
				if (prevBatch != -1)
				{
					m_drawBatchs[prevBatch].next = newBatch;
					m_drawBatchs.SetUpdated(prevBatch);
				}
				else
					drawLodInfo.firstBatch = newBatch;
				prevBatch = newBatch;

				DrawInfo drawInfo;
				drawInfo.archetypeInfo = archetypeInfo;
				drawInfo.primTopology = (EPrimTopology)meshRef.primType;
				drawInfo.ownerArchetype = slot;
				drawInfo.material = material;
				drawInfo.batchIdx = newBatch;
				drawInfo.lodNumber = i;

				drawInfos.append(drawInfo);
				hasBodyGroups = true;
			}
		}

		if (!hasBodyGroups)
			continue;

		addLodInfo(drawLodInfo);
	}

	// impostor is the last LOD of every body group. It has no vertices: the shader builds it from
	// the index values, which are equal to the vertex id because the indirect draws have base vertex 0
	const CEqStudioGeom::Impostor& impostor = geom->GetImpostor();
	if (numLods && geom->GetImpostorLod() != -1 && !(impostor.material->GetFlags() & MATERIAL_FLAG_INVISIBLE))
	{
		GPUIndexedBatch drawBatch;
		drawBatch.firstIndex = impostor.firstIndex;
		drawBatch.indexCount = impostor.indexCount;

		GPULodInfo drawLodInfo;
		drawLodInfo.distance = impostor.distance;
		drawLodInfo.firstBatch = m_drawBatchs.Add(drawBatch);

		DrawInfo drawInfo;
		drawInfo.archetypeInfo = archetypeInfo;
		drawInfo.primTopology = PRIM_TRIANGLES;
		drawInfo.ownerArchetype = slot;
		drawInfo.material = impostor.material;
		drawInfo.batchIdx = drawLodInfo.firstBatch;
		drawInfo.lodNumber = numLods;

		drawInfos.append(drawInfo);
		addLodInfo(drawLodInfo);
	}

	AddArchetypeDrawInfos(drawInfos);
}

void GRIMBaseRenderer::InitDrawArchetype(GRIMArchetype slot, const GRIMArchetypeDesc& desc)
{
	bool isSlotTaken = false;
	{
		CScopedMutex m(s_grimRendererMutex);
		isSlotTaken = m_drawLodsList(slot);
	}

	if (isSlotTaken)
	{
		// first we need to drop data of this archetype
		DestroyArchetypeData(slot);
	}

	FixedArray<GPUBufferView, MAX_VERTEXSTREAM> vertexBuffers;

	MeshInstanceFormatRef instFormat = desc.meshInstanceFormat;
	instFormat.usedLayoutBits = 0;
	int instanceStreamId = -1;

	int vbId = 0;
	for (int i = 0; i < instFormat.layout.numElem(); ++i)
	{
		const VertexLayoutDesc& layoutDesc = instFormat.layout[i];
		instFormat.usedLayoutBits |= (1 << i);

		if (instanceStreamId == -1 && layoutDesc.stepMode == VERTEX_STEPMODE_INSTANCE)
		{
			instanceStreamId = vertexBuffers.numElem();
			vertexBuffers.append(GPUBufferView{});
		}
		else
			vertexBuffers.append(desc.vertexBuffers[vbId++]);
	}
	ASSERT_MSG(instanceStreamId != -1, "Vertex format %s is not configured for instanced rendering", instFormat.name);
	instFormat.usedLayoutBits |= (1 << instanceStreamId);

	ArchetypeInfo::PTR_T archetypeInfo = CRefPtr_new(ArchetypeInfo);
	archetypeInfo->name = desc.name;
	archetypeInfo->indexFormat = desc.indexFormat;
	archetypeInfo->meshInstFormat = instFormat;
	archetypeInfo->vertexBuffers.append(vertexBuffers);
	archetypeInfo->instanceStreamId = instanceStreamId;
	archetypeInfo->indexBuffer = desc.indexBuffer;

	if (grim_dbgLogArchetypes.GetBool())
		MsgInfo("GRIM: creating archetype %d (%s)\n", slot, archetypeInfo->name.ToCString());

	Array<DrawInfo> drawInfos(PP_SL);

	int prevLod = -1;
	int numLods = 0;
	for (const GRIMArchetypeDesc::LodInfo& lodInfo : desc.lods)
	{
		GPULodInfo drawLodInfo;
		drawLodInfo.distance = lodInfo.distance;

		bool hasBodyGroups = false;
		int prevBatch = -1;
		for (int i = lodInfo.firstBatch; i < lodInfo.firstBatch + lodInfo.batchCount; ++i)
		{
			const GRIMArchetypeDesc::Batch& batch = desc.batches[i];
			//if (batch.material->GetFlags() & MATERIAL_FLAG_INVISIBLE)
			//	continue;

			GPUIndexedBatch drawBatch;
			drawBatch.firstIndex = batch.firstIndex;
			drawBatch.indexCount = batch.indexCount;

			const int newBatch = m_drawBatchs.Add(drawBatch);
			if (prevBatch != -1)
			{
				m_drawBatchs[prevBatch].next = newBatch;
				m_drawBatchs.SetUpdated(prevBatch);
			}
			else
				drawLodInfo.firstBatch = newBatch;
			prevBatch = newBatch;

			DrawInfo drawInfo;
			drawInfo.archetypeInfo = archetypeInfo;
			drawInfo.primTopology = batch.primTopology;
			drawInfo.ownerArchetype = slot;
			drawInfo.material = batch.material;
			drawInfo.batchIdx = newBatch;
			drawInfo.lodNumber = numLods;

			drawInfos.append(drawInfo);
			hasBodyGroups = true;
		}

		if (!hasBodyGroups)
			continue;

		const int newLod = m_drawLodInfos.Add(drawLodInfo);
		if (prevLod != -1)
		{
			m_drawLodInfos[prevLod].next = newLod;
			m_drawLodInfos.SetUpdated(prevLod);
		}
		else
		{
			CScopedMutex m(s_grimRendererMutex);
			m_drawLodsList[slot].firstLodInfo = newLod;
			m_drawLodsList.SetUpdated(slot);
		}
		prevLod = newLod;

		++numLods;
	}

	AddArchetypeDrawInfos(drawInfos);
}

void GRIMBaseRenderer::DestroyDrawArchetype(GRIMArchetype archetype)
{
	if(archetype == GRIM_INVALID_ARCHETYPE)
		return;

	CScopedMutex m(s_grimRendererMutex);
	if (!m_drawLodsList(archetype))
		return;

	// it could be created or updated after the last sync, the data for it is not needed anymore.
	// Studio model might be already deleted at the next sync
	for (int i = m_pendingArchetypes.numElem() - 1; i >= 0; --i)
	{
		if (m_pendingArchetypes[i].slot == archetype)
			m_pendingArchetypes.removeIndex(i);
	}

	m_pendingDeletion.addUnique(archetype);
}

EqStringRef GRIMBaseRenderer::DbgGetArchetypeName(GRIMArchetype archetypeId) const
{
	if(!m_drawLodsList(archetypeId))
		return nullptr;

	const int firstLodInfo = m_drawLodsList[archetypeId].firstLodInfo;
	if(firstLodInfo == -1)
		return nullptr;

	const int firstBatch = m_drawLodInfos[firstLodInfo].firstBatch;
	if(firstBatch == -1)
	{
		ASSERT_FAIL("No batchs for archetype %d\n", archetypeId);
		return nullptr;
	}

	const int cmdIdx = m_drawBatchs[firstBatch].cmdIdx;
	if(cmdIdx == -1)
	{
		ASSERT_FAIL("No cmd for lod %d batch %d of archetype %d\n", firstLodInfo, firstBatch, archetypeId);
		return nullptr;
	}

	if(!m_drawInfos[cmdIdx].archetypeInfo)
	{
		ASSERT_FAIL("Missing archetypeInfo lod %d batch %d of archetype %d\n", firstLodInfo, firstBatch, archetypeId);
		return nullptr;
	}

	return m_drawInfos[cmdIdx].archetypeInfo->name;
}

void GRIMBaseRenderer::DbgInvalidateAllData()
{
	CScopedMutex m(s_grimRendererMutex);
	for(int i = 0; i < m_drawBatchs.NumSlots(); ++i)
	{
		if(m_drawBatchs(i))
			m_drawBatchs.SetUpdated(i);
	}

	for(int i = 0; i < m_drawLodInfos.NumSlots(); ++i)
	{
		if (m_drawLodInfos(i))
			m_drawLodInfos.SetUpdated(i);
	}

	for(int i = 0; i < m_drawLodsList.NumSlots(); ++i)
	{
		if(m_drawLodsList(i))
			m_drawLodsList.SetUpdated(i);
	}

	m_buffersUpdated = 0;
	m_dbgInvalidated = true;
}

void GRIMBaseRenderer::DestroyArchetypeData(GRIMArchetype slot)
{
	struct ItemInfo {
		enum EWhat
		{
			BATCH,
			LODINFO
		};
		int index : 24;
		int what : 8;
	};
	static thread_local Array<ItemInfo> delItems(PP_SL);
	delItems.clear();
	delItems.reserve(64);

	// draw infos of archetype are allocated as single range
	int firstCmdIdx = COM_INT_MAX;
	int numCmds = 0;

	GPULodList lodList;
	{
		// other threads reserve slots, the data can be reallocated
		CScopedMutex m(s_grimRendererMutex);
		lodList = m_drawLodsList[slot];
	}
	for (int lodIdx = lodList.firstLodInfo; lodIdx != -1; lodIdx = m_drawLodInfos[lodIdx].next)
	{
		const GPULodInfo lodInfo = m_drawLodInfos[lodIdx];
		for (int batchIdx = lodInfo.firstBatch; batchIdx != -1; batchIdx = m_drawBatchs[batchIdx].next)
		{
			firstCmdIdx = maMin(firstCmdIdx, m_drawBatchs[batchIdx].cmdIdx);
			++numCmds;
			delItems.appendEmplace(batchIdx, ItemInfo::BATCH);
		}
		delItems.appendEmplace(lodIdx, ItemInfo::LODINFO);
	}

	if (grim_dbgLogArchetypes.GetBool())
		MsgInfo("GRIM: freed archetype %d (%s)\n", slot, DbgGetArchetypeName(slot).ToCString());

	if (numCmds > 0)
		FreeDrawInfoRange(firstCmdIdx, numCmds);

	for (ItemInfo& item : delItems)
	{
		switch (item.what)
		{
		case ItemInfo::BATCH:
			m_drawBatchs.Remove(item.index);
			break;
		case ItemInfo::LODINFO:
			m_drawLodInfos.Remove(item.index);
			break;;
		}
	}

	// reset to defaults
	{
		CScopedMutex m(s_grimRendererMutex);
		m_drawLodsList.Update(slot, GPULodList{});
	}
}

bool GRIMBaseRenderer::IsValidDrawInfo(int cmdIdx) const
{
	return m_drawInfos.inRange(cmdIdx) && m_drawInfos[cmdIdx].ownerArchetype != GRIM_INVALID_ARCHETYPE;
}

void GRIMBaseRenderer::AddArchetypeDrawInfos(Array<DrawInfo>& drawInfos)
{
	if (drawInfos.isEmpty())
		return;

	// keep batches with same material and topology next to each other (in LOD order)
	// so their indirect commands can be drawn with single multi-draw
	arraySort(drawInfos, [](const DrawInfo& a, const DrawInfo& b) {
		if (a.material.Ptr() != b.material.Ptr())
			return a.material.Ptr() < b.material.Ptr() ? -1 : 1;
		if (a.primTopology != b.primTopology)
			return static_cast<int>(a.primTopology) - static_cast<int>(b.primTopology);
		if (a.lodNumber != b.lodNumber)
			return a.lodNumber - b.lodNumber;
		return a.batchIdx - b.batchIdx;
	});

	const int firstCmdIdx = AllocDrawInfoRange(drawInfos.numElem());
	for (int i = 0; i < drawInfos.numElem(); ++i)
	{
		const DrawInfo& drawInfo = drawInfos[i];
		m_drawInfos[firstCmdIdx + i] = drawInfo;
		m_drawBatchs[drawInfo.batchIdx].cmdIdx = firstCmdIdx + i;
	}
}

int GRIMBaseRenderer::AllocDrawInfoRange(int count)
{
	ASSERT(count > 0);
	m_numDrawInfos += count;

	for (int i = 0; i < m_drawInfoFreeRanges.numElem(); ++i)
	{
		DrawInfoRange& range = m_drawInfoFreeRanges[i];
		if (range.count < count)
			continue;

		const int firstCmdIdx = range.first;
		range.first += count;
		range.count -= count;
		if (range.count == 0)
			m_drawInfoFreeRanges.removeIndex(i);

		return firstCmdIdx;
	}

	const int firstCmdIdx = m_drawInfos.numElem();
	for (int i = 0; i < count; ++i)
		m_drawInfos.append(DrawInfo{});

	return firstCmdIdx;
}

void GRIMBaseRenderer::FreeDrawInfoRange(int firstCmdIdx, int count)
{
	ASSERT(firstCmdIdx >= 0 && firstCmdIdx + count <= m_drawInfos.numElem());

	for (int i = firstCmdIdx; i < firstCmdIdx + count; ++i)
	{
		ASSERT_MSG(IsValidDrawInfo(i), "Draw info %d is not allocated", i);
		m_drawInfos[i] = DrawInfo{};
	}
	m_numDrawInfos -= count;

	int rangeIdx = 0;
	while (rangeIdx < m_drawInfoFreeRanges.numElem() && m_drawInfoFreeRanges[rangeIdx].first < firstCmdIdx)
		++rangeIdx;
	m_drawInfoFreeRanges.insert(DrawInfoRange{ firstCmdIdx, count }, rangeIdx);

	// merge with adjacent free ranges
	if (rangeIdx + 1 < m_drawInfoFreeRanges.numElem())
	{
		DrawInfoRange& range = m_drawInfoFreeRanges[rangeIdx];
		const DrawInfoRange& nextRange = m_drawInfoFreeRanges[rangeIdx + 1];
		if (range.first + range.count == nextRange.first)
		{
			range.count += nextRange.count;
			m_drawInfoFreeRanges.removeIndex(rangeIdx + 1);
		}
	}

	if (rangeIdx > 0)
	{
		DrawInfoRange& prevRange = m_drawInfoFreeRanges[rangeIdx - 1];
		const DrawInfoRange& range = m_drawInfoFreeRanges[rangeIdx];
		if (prevRange.first + prevRange.count == range.first)
		{
			prevRange.count += range.count;
			m_drawInfoFreeRanges.removeIndex(rangeIdx);
		}
	}

	// free range at the end shrinks the draw info list
	if (m_drawInfoFreeRanges.numElem())
	{
		const DrawInfoRange lastRange = m_drawInfoFreeRanges.back();
		if (lastRange.first + lastRange.count == m_drawInfos.numElem())
		{
			m_drawInfos.setNum(lastRange.first, false);
			m_drawInfoFreeRanges.popBack();
		}
	}
}

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
bool GRIMBaseRenderer::DbgIsDrawStatsEnabled() const
{
	// the UI of the previous frame keeps the statistics on for the current one
	return m_drawFrame - Atomic::Load(m_dbgUIDrawFrame) <= 1;
}
#endif

void GRIMBaseRenderer::SyncArchetypes(IGPUCommandRecorder* cmdRecorder)
{
	++m_drawFrame;

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	{
		CScopedMutex m(s_grimRendererMutex);
		m_dbgLastDrawStats.swap(m_dbgDrawStats);
		m_dbgDrawStats.clear();
	}
#endif

	m_instAllocator.SyncGrid(cmdRecorder, [this](int instanceId, maBox& outBounds) {
		return GetInstanceGridBounds(instanceId, outBounds);
	}, m_updDataBuffer, m_updIdxsBuffer);

	if(IsSync())
		return;

	// both lists are taken at once: DestroyDrawArchetype drops the pending data of the archetype
	Array<PendingDesc> pending(PP_SL);
	Array<GRIMArchetype> pendingDeletion(PP_SL);
	{
		CScopedMutex m(s_grimRendererMutex);
		m_pendingArchetypes.swap(pending);
		m_pendingDeletion.swap(pendingDeletion);

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
		// not when the archetype is created, Draw of other threads reads it
		if (m_drawLodsList.NumSlots() + 1 > m_dbgHiddenArchetypes.numBits())
			m_dbgHiddenArchetypes.resize(m_drawLodsList.NumSlots() + 1);
		for (const PendingDesc& desc : pending)
			m_dbgHiddenArchetypes.setFalse(desc.slot);
#endif
	}

	// before we send anything to GPU, we need to commit new archetypes
	// destroy pending first so we can place new ones at their slots
	for (GRIMArchetype slot : pendingDeletion)
	{
		DestroyArchetypeData(slot);

		CScopedMutex m(s_grimRendererMutex);
		m_drawLodsList.Remove(slot);
	}

	for (PendingDesc& pending : pending)
	{
		if(!pending.isUpdate)
		{
			ASSERT_MSG(m_drawLodsList(pending.slot), "Archetype slot %d is not reserved", pending.slot);
		}

		if (pending.type == PendingDesc::TYPE_GRIM)
			InitDrawArchetype(pending.slot, pending.desc);
		else if (pending.type == PendingDesc::TYPE_STUDIO)
			InitDrawArchetype(pending.slot, pending.egfDesc.geom, pending.egfDesc.vertFormat, pending.egfDesc.bodyGroupFlags, pending.egfDesc.skinIdx, pending.extraVertexBuffers, pending.extraLayoutBits);
	}

	// we have to sync desc buffers first
	bool buffersUpdated = false;	
	{
		CScopedMutex m(s_grimRendererMutex);
		if (m_drawLodsList.Sync(cmdRecorder, GRIMLock::EmptyLock, m_updDataBuffer, m_updIdxsBuffer))
			buffersUpdated = true;
	}

	if (m_drawLodInfos.Sync(cmdRecorder, GRIMLock::EmptyLock, m_updDataBuffer, m_updIdxsBuffer))
		buffersUpdated = true;

	if (m_drawBatchs.Sync(cmdRecorder, GRIMLock::EmptyLock, m_updDataBuffer, m_updIdxsBuffer))
		buffersUpdated = true;
	
	if (!buffersUpdated)
		return;

	m_dbgInvalidated = false;
	++m_buffersUpdated;

	m_updateBindGroup0 = g_renderAPI->CreateBindGroup(m_prepareDrawIndirectPipeline,
		Builder<BindGroupDesc>()
		.GroupIndex(0)
		.Buffer(StringIdConst24("drawBatchs"), m_drawBatchs.GetGPUData().Get<IGPUBuffer>())
		.Buffer(StringIdConst24("drawLodInfos"), m_drawLodInfos.GetGPUData().Get<IGPUBuffer>())
		.Buffer(StringIdConst24("drawLodsList"), m_drawLodsList.GetGPUData().Get<IGPUBuffer>())
		.End()
	);

	m_cullBindGroup0 = g_renderAPI->CreateBindGroup(m_cullInstancesPipeline,
		Builder<BindGroupDesc>()
		.GroupIndex(0)
		.Buffer(StringIdConst24("drawLodInfos"), m_drawLodInfos.GetGPUData().Get<IGPUBuffer>())
		.Buffer(StringIdConst24("drawLodsList"), m_drawLodsList.GetGPUData().Get<IGPUBuffer>())
		.End()
	);
}

//--------------------------------------------------------------------

maIntVec2 GRIMBaseRenderer::VisCalcWorkSize(int length) const
{
	constexpr int GPUVIS_GROUP_SIZE = 256;
	constexpr int GPUVIS_MAX_DIM_GROUPS = 1024;
	constexpr int GPUVIS_MAX_DIM_THREADS = (GPUVIS_GROUP_SIZE * GPUVIS_MAX_DIM_GROUPS);

	maIntVec2 result;
	if (length <= GPUVIS_MAX_DIM_THREADS)
	{
		result.x = (length - 1) / GPUVIS_GROUP_SIZE + 1;
		result.y = 1;
	}
	else
	{
		result.x = GPUVIS_MAX_DIM_GROUPS;
		result.y = (length - 1) / GPUVIS_MAX_DIM_THREADS + 1;
	}

	return result;
}

void GRIMBaseRenderer::CollectGridBlocks(IntermediateState& intermediate)
{
	PROF_EVENT_F();

	intermediate.visibleGridBlocks.clear();
	const GRIMSpatialGrid& grid = m_instAllocator.GetGrid();
	if (!grid.IsEnabled())
		return;

	const GRIMSpatialGrid::CellPool& gridCells = grid.GetCells();
	const GRIMSpatialGrid::InstanceBlockPool& gridBlocks = grid.GetInstanceBlocks();
	const GRIMRenderState& renderState = intermediate.renderState;

	maVec3 viewPos;
	float maxDistance = 0.0f;
	const bool distanceLimit = GetGridView(renderState, viewPos, maxDistance);

	int instanceCount = 0;
	int testedCells = 0;
	int visibleCells = 0;

	auto addCell = [&](int cellIdx) {
		const GRIMSpatialGrid::Cell& cell = gridCells[cellIdx];
		if (cell.count == 0)
			return;

		++testedCells;

		// cell 0 has instances without grid bounds
		if (cellIdx > 0)
		{
			if (distanceLimit && maDistance(viewPos, cell.bounds.ClampPoint(viewPos)) > maxDistance)
				return;

			if (!IsGridCellVisible(renderState, cell.bounds))
				return;
		}

		// the first block of the list is the one being filled, the others are full
		int blockCount = (cell.count - 1) % GRIM_GRID_INSTANCE_SLOT_COUNT + 1;
		for (int block = cell.firstBlock; block != -1; block = gridBlocks[block].next)
		{
			intermediate.visibleGridBlocks.append(maIntVec2(block, blockCount));
			blockCount = GRIM_GRID_INSTANCE_SLOT_COUNT;
		}

		instanceCount += cell.count;
		++visibleCells;
	};

	addCell(0);

	// Ring r holds the cells r steps away from the view cell, its squares are at least (r - 1) cells
	// from the view position and the cell bounds leave the square by at most the max half extent.
	// The walk is used while it visits fewer cells than there are.
	int maxRing = -1;
	if (distanceLimit)
	{
		const float ringReach = (maxDistance + grid.GetMaxHalfExtent()) / grid.GetCellSize();
		if (ringReach < SHRT_MAX)
		{
			const int rings = static_cast<int>(ringReach) + 1;
			if (maSqr(2 * rings + 1) < gridCells.NumElem())
				maxRing = rings;
		}
	}

	if (maxRing >= 0)
	{
		// near cells come first
		for (SpiralIterator it(grid.GetCellCoord(viewPos), SpiralIterator::GetIterations(maxRing)); !it.AtEnd(); ++it)
		{
			const maIntVec2 cellCoord = *it;
			if (cellCoord.x < SHRT_MIN || cellCoord.x > SHRT_MAX || cellCoord.y < SHRT_MIN || cellCoord.y > SHRT_MAX)
				continue;

			const int cellIdx = grid.FindCell(cellCoord);
			if (cellIdx > 0)
				addCell(cellIdx);
		}
	}
	else
	{
		for (int cellIdx = 1; cellIdx < gridCells.NumSlots(); ++cellIdx)
		{
			if (gridCells(cellIdx))
				addCell(cellIdx);
		}
	}

	intermediate.testedGridCells = testedCells;
	intermediate.visibleGridCells = visibleCells;
	intermediate.visibleGridInstances = instanceCount;

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	GRIMRenderState::DbgStats& dbgStats = intermediate.renderState.dbgStats;
	dbgStats.testedGridCells = testedCells;
	dbgStats.visibleGridCells = visibleCells;
	dbgStats.visibleGridBlocks = intermediate.visibleGridBlocks.numElem();
	dbgStats.filterBound = instanceCount;
#endif
}

void GRIMBaseRenderer::CullGridCells_Compute(IntermediateState& intermediate)
{
	CollectGridBlocks(intermediate);

	GRIMRenderState& rendState = intermediate.renderState;
	ArrayCRef<maIntVec2> visibleGridBlocks = intermediate.visibleGridBlocks;
	if (visibleGridBlocks.numElem() > 0)
		intermediate.cmdRecorder->WriteBuffer(rendState.visibleGridBlocksBuffer, visibleGridBlocks.ptr(), sizeof(visibleGridBlocks[0]) * visibleGridBlocks.numElem(), 0);

	const int gridBlocksCount[] = {
		visibleGridBlocks.numElem(), 1, 1, 0,
		intermediate.testedGridCells, intermediate.visibleGridCells, intermediate.visibleGridInstances, 0
	};
	static_assert(sizeof(gridBlocksCount) == GRIM_GRID_BLOCKS_COUNT_SIZE);
	intermediate.cmdRecorder->WriteBuffer(rendState.gridBlocksCountBuffer, gridBlocksCount, sizeof(gridBlocksCount), 0);
}

IGPUBindGroup* GRIMCachedBindGroup::Get(IGPUComputePipeline* pipeline, const BindGroupDesc& bindGroupDesc)
{
	bool changed = !m_bindGroup || m_pipeline != pipeline || m_groupIdx != bindGroupDesc.groupIdx || m_buffers.numElem() != bindGroupDesc.entries.numElem();
	for (int i = 0; !changed && i < m_buffers.numElem(); ++i)
	{
		const BindGroupDesc::Entry& entry = bindGroupDesc.entries[i];
		const BufferEntry& cached = m_buffers[i];
		changed = entry.type != BINDENTRY_BUFFER || entry.binding != cached.binding || entry.buffer.ptr != cached.buffer.Ptr()
			|| entry.buffer.offset != cached.offset || entry.buffer.size != cached.size;
	}

	if (!changed)
		return m_bindGroup;

	m_bindGroup = g_renderAPI->CreateBindGroup(pipeline, bindGroupDesc);
	m_pipeline.Assign(pipeline);
	m_groupIdx = bindGroupDesc.groupIdx;
	m_buffers.clear();
	for (const BindGroupDesc::Entry& entry : bindGroupDesc.entries)
	{
		ASSERT_MSG(entry.type == BINDENTRY_BUFFER, "GRIMCachedBindGroup supports buffers only");
		BufferEntry& cached = m_buffers.append();
		cached.buffer.Assign(entry.buffer.ptr);
		cached.offset = entry.buffer.offset;
		cached.size = entry.buffer.size;
		cached.binding = entry.binding;
	}
	return m_bindGroup;
}

void GRIMBaseRenderer::CalcIndirectWorkGroups(IGPUComputePassRecorder* computeRecorder, const GPUBufferView& countBuffer, IGPUBufferPtr& outDispatchArgs, GRIMCachedBindGroup& bindGroup) const
{
	if (!outDispatchArgs)
		outDispatchArgs = g_renderAPI->CreateBuffer(BufferInfo(sizeof(int), 4), BUFFERUSAGE_INDIRECT | BUFFERUSAGE_STORAGE, "InstDispatchArgs");

	computeRecorder->SetPipeline(m_filterCalcWorkGroupsPipeline);
	computeRecorder->SetBindGroup(0, bindGroup.Get(m_filterCalcWorkGroupsPipeline,
		Builder<BindGroupDesc>()
		.GroupIndex(0)
		.Buffer(StringIdConst24("countBuffer"), countBuffer)
		.Buffer(StringIdConst24("dispatchArgs"), outDispatchArgs)
		.End()
	));
	// the pass before it in the same compute pass may leave its group 1 bound
	computeRecorder->SetBindGroup(1, nullptr);
	computeRecorder->DispatchWorkgroups(1);
}

void GRIMBaseRenderer::FilterInstances_Compute(IntermediateState& intermediate)
{
	CGPUScopedDbgGroup g("FilterInstances", intermediate.cmdRecorder);
	PROF_EVENT_F();

	struct Params {
		int maxInstanceIds;		// Filter: number of instance slots
		int groupMaskInclude;
		int groupMaskExclude;
		int overrideLodIdx;
	};

	const bool useGrid = m_instAllocator.GetGrid().IsEnabled();

	Params params;
	params.maxInstanceIds = m_instAllocator.GetSyncedInstanceSlotsCount();
	params.groupMaskInclude = intermediate.renderState.groupMaskInclude & m_drawSettings.groupMaskInclude;
	params.groupMaskExclude = intermediate.renderState.groupMaskExclude | m_drawSettings.groupMaskExclude;
	params.overrideLodIdx = m_drawSettings.overrideLodIdx;

	GRIMRenderState& rendState = intermediate.renderState;

	// the count is in its own buffer: D3D11 (WebGPU) can not bind one buffer to two UAV slots of a pass
	const int countBufferSize = sizeof(maIntVec4) * 2;
	const int bufferSize = sizeof(GPUInstanceInfo) * maMax(1, intermediate.maxNumberOfObjects);

	const BufferInfo filterParamsBufferInfo(1, sizeof(params));
	if (!rendState.filterParamsBuffer)
		rendState.filterParamsBuffer = g_renderAPI->CreateBuffer(filterParamsBufferInfo, BUFFERUSAGE_UNIFORM | BUFFERUSAGE_COPY_DST, "FilterParams");
	intermediate.cmdRecorder->WriteBuffer(rendState.filterParamsBuffer, &params, sizeof(params), 0);

	if (!rendState.filteredInstancesCountBuffer)
		rendState.filteredInstancesCountBuffer = g_renderAPI->CreateBuffer(BufferInfo(1, countBufferSize), BUFFERUSAGE_UNIFORM | BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_DST, "InstanceInfosFilteredCount");
	intermediate.cmdRecorder->ClearBuffer(rendState.filteredInstancesCountBuffer, 0, countBufferSize);

	// not cleared: the passes after the filter read the instances below the count only
	if (!rendState.filteredInstancesBuffer || rendState.filteredInstancesBuffer->GetSize() < bufferSize)
		rendState.filteredInstancesBuffer = g_renderAPI->CreateBuffer(BufferInfo(1, bufferSize), BUFFERUSAGE_STORAGE, "InstanceInfosFiltered");

	const GPUBufferView filteredInstanceInfosBuffer{ rendState.filteredInstancesBuffer, 0, bufferSize };
	const GPUBufferView filteredInstanceCountBuffer{ rendState.filteredInstancesCountBuffer, 0, countBufferSize };

	IGPUComputePassRecorderPtr computeRecorder;
	if (useGrid)
	{
		// every instance block can be visible
		const BufferInfo visibleGridBlocksBufferInfo(sizeof(maIntVec2), maMax(1, m_instAllocator.GetGrid().GetInstanceBlocks().NumSlots()));
		if (!rendState.visibleGridBlocksBuffer || rendState.visibleGridBlocksBuffer->GetSize() < visibleGridBlocksBufferInfo.GetBufferSize())
			rendState.visibleGridBlocksBuffer = g_renderAPI->CreateBuffer(visibleGridBlocksBufferInfo, BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_DST, "InstVisibleGridBlocks");

		if (!rendState.gridBlocksCountBuffer)
			rendState.gridBlocksCountBuffer = g_renderAPI->CreateBuffer(BufferInfo(1, GRIM_GRID_BLOCKS_COUNT_SIZE), BUFFERUSAGE_INDIRECT | BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_SRC | BUFFERUSAGE_COPY_DST, "InstGridBlocksCount");

		const int gridBlocksCount[] = { 0, 1, 1, 0, 0, 0, 0, 0 };
		static_assert(sizeof(gridBlocksCount) == GRIM_GRID_BLOCKS_COUNT_SIZE);
		intermediate.cmdRecorder->WriteBuffer(rendState.gridBlocksCountBuffer, gridBlocksCount, sizeof(gridBlocksCount), 0);

		{
			CGPUScopedDbgGroup gc("CullGridCells", intermediate.cmdRecorder);
			CullGridCells_Compute(intermediate);
		}

		computeRecorder = intermediate.cmdRecorder->BeginComputePass("FilterGridInstances");

		IGPUBindGroup* srcInstancesBindGroup = rendState.bindGroups.filterInstances.Get(m_filterGridInstancesPipeline,
			Builder<BindGroupDesc>()
			.GroupIndex(0)
			.Buffer(StringIdConst24("archetypeIds"), m_instAllocator.GetInstanceArchetypesBuffer())
			.Buffer(StringIdConst24("groupMasks"), m_instAllocator.GetInstanceGroupMaskBuffer())
			.Buffer(StringIdConst24("drawParams"), rendState.filterParamsBuffer, 0, sizeof(params))
			.Buffer(StringIdConst24("gridInstanceBlocks"), m_instAllocator.GetGrid().GetInstanceBlocksBuffer())
			.Buffer(StringIdConst24("visibleGridBlocks"), rendState.visibleGridBlocksBuffer)
			.End()
		);

		IGPUBindGroup* drawnInstancesBindGroup = rendState.bindGroups.filterResult.Get(m_filterGridInstancesPipeline,
			Builder<BindGroupDesc>()
			.GroupIndex(1)
			.Buffer(StringIdConst24("instanceInfos"), filteredInstanceInfosBuffer)
			.Buffer(StringIdConst24("countBuffer"), filteredInstanceCountBuffer)
			.End()
		);

		computeRecorder->SetPipeline(m_filterGridInstancesPipeline);
		computeRecorder->SetBindGroup(0, srcInstancesBindGroup);
		computeRecorder->SetBindGroup(1, drawnInstancesBindGroup);

		// one work group per visible instance block
		computeRecorder->DispatchWorkgroupsIndirect(rendState.gridBlocksCountBuffer, 0);
	}
	else
	{
		computeRecorder = intermediate.cmdRecorder->BeginComputePass("FilterInstances");

		IGPUBindGroup* srcInstancesBindGroup = rendState.bindGroups.filterInstances.Get(m_filterInstancesPipeline,
			Builder<BindGroupDesc>()
			.GroupIndex(0)
			.Buffer(StringIdConst24("archetypeIds"), m_instAllocator.GetInstanceArchetypesBuffer())
			.Buffer(StringIdConst24("groupMasks"), m_instAllocator.GetInstanceGroupMaskBuffer())
			.Buffer(StringIdConst24("drawParams"), rendState.filterParamsBuffer, 0, sizeof(params))
			.End()
		);

		IGPUBindGroup* drawnInstancesBindGroup = rendState.bindGroups.filterResult.Get(m_filterInstancesPipeline,
			Builder<BindGroupDesc>()
			.GroupIndex(1)
			.Buffer(StringIdConst24("instanceInfos"), filteredInstanceInfosBuffer)
			.Buffer(StringIdConst24("countBuffer"), filteredInstanceCountBuffer)
			.End()
		);

		// filter instances by group mask
		computeRecorder->SetPipeline(m_filterInstancesPipeline);
		computeRecorder->SetBindGroup(0, srcInstancesBindGroup);
		computeRecorder->SetBindGroup(1, drawnInstancesBindGroup);

		const maIntVec2 workGroups = VisCalcWorkSize(params.maxInstanceIds);
		computeRecorder->DispatchWorkgroups(workGroups.x, workGroups.y);
	}

	// work groups of the cull pass
	CalcIndirectWorkGroups(computeRecorder, GPUBufferView{ rendState.filteredInstancesCountBuffer, 0, sizeof(int) }, rendState.cullDispatchArgsBuffer, rendState.bindGroups.cullDispatchArgs);
	computeRecorder->Complete();

	intermediate.filteredInstanceInfosBuffer = filteredInstanceInfosBuffer;
	intermediate.filteredInstanceCountBuffer = filteredInstanceCountBuffer;
}

void GRIMBaseRenderer::FilterInstances_Software(IntermediateState& intermediate)
{
	PROF_EVENT_F();

	const int groupMaskInclude = intermediate.renderState.groupMaskInclude & m_drawSettings.groupMaskInclude;
	const int groupMaskExclude = intermediate.renderState.groupMaskExclude | m_drawSettings.groupMaskExclude;
	const int overrideLodIdx = m_drawSettings.overrideLodIdx;
	Array<GPUInstanceInfo>& instanceInfos = intermediate.instanceInfos;

	instanceInfos.reserve(intermediate.maxNumberOfObjects);

	auto filterInstance = [&](int i) {
		const GRIMArchetype archetypeId = m_instAllocator.GetInstanceArchetypeId(i);
		if (archetypeId == GRIM_INVALID_ARCHETYPE)
			return;

		// skip non-initialized instances
		if (!m_instAllocator.GetInstanceIsSync(i))
			return;

		const int instGroupMask = m_instAllocator.GetInstanceGroupMask(i);
		if (instGroupMask && ((instGroupMask & groupMaskInclude) == 0 || (instGroupMask & groupMaskExclude) != 0))
			return;

		GPUInstanceInfo& instInfo = instanceInfos.append();
		instInfo.instanceId = i;
		instInfo.packedArchetypeId = archetypeId | (overrideLodIdx << GPUInstanceInfo::ARCHETYPE_BITS);
	};

	if (m_instAllocator.GetGrid().IsEnabled())
	{
		const GRIMSpatialGrid::InstanceBlockPool& gridBlocks = m_instAllocator.GetGrid().GetInstanceBlocks();
		for (const maIntVec2& block : intermediate.visibleGridBlocks)
		{
			m_instAllocator.ReadInPortions(block.y, [&](int first, int end) {
				for (int i = first; i < end; ++i)
					filterInstance(gridBlocks[block.x].instanceIds[i]);
			});
		}
		return;
	}

	m_instAllocator.ReadInPortions(m_instAllocator.GetSyncedInstanceSlotsCount(), [&](int first, int end) {
		for (int i = first; i < end; ++i)
			filterInstance(i);
	});
}

void GRIMBaseRenderer::UpdateInstanceBounds_Compute(IntermediateState& intermediate)
{
	CGPUScopedDbgGroup g("UpdateInstanceBounds", intermediate.cmdRecorder);
	PROF_EVENT_F();

	GRIMRenderState& rendState = intermediate.renderState;

	IGPUComputePassRecorderPtr computeRecorder = intermediate.cmdRecorder->BeginComputePass("CalcInstanceBounds");

	// work groups of FillInstanceIds
	CalcIndirectWorkGroups(computeRecorder, GPUBufferView{ rendState.culledInstanceCountBuffer, 0, sizeof(int) }, rendState.fillDispatchArgsBuffer, rendState.bindGroups.fillDispatchArgs);

	// InitBounds
	{
		computeRecorder->SetPipeline(m_initBoundsPipeline);

		IGPUBindGroup* bindGroup0 = rendState.bindGroups.initBounds.Get(m_initBoundsPipeline,
			Builder<BindGroupDesc>()
			.GroupIndex(0)
			.Buffer(StringIdConst24("drawInstanceBounds"), rendState.drawInstanceBoundsBuffer)
			.Buffer(StringIdConst24("boundFirstIdx"), rendState.boundFirstIdxBuffer)
			.End());

		computeRecorder->SetBindGroup(0, bindGroup0);

		constexpr int GROUP_SIZE = 32;
		const int numArchetypes = m_drawLodsList.NumSlots();
		computeRecorder->DispatchWorkgroups(numArchetypes / GROUP_SIZE + 1);
	}

	// FillInstanceIds
	{
		computeRecorder->SetPipeline(m_fillInstanceIdsPipeline);

		IGPUBindGroup* instancesBindGroup = rendState.bindGroups.fillInstances.Get(m_fillInstanceIdsPipeline,
			Builder<BindGroupDesc>()
			.GroupIndex(0)
			.Buffer(StringIdConst24("instanceInfos"), rendState.culledInstanceInfosBuffer)
			.Buffer(StringIdConst24("instanceInfosCount"), rendState.culledInstanceCountBuffer)
			.End());

		IGPUBindGroup* drawDataBindGroup = rendState.bindGroups.fillDrawData.Get(m_fillInstanceIdsPipeline,
			Builder<BindGroupDesc>()
			.GroupIndex(1)
			.Buffer(StringIdConst24("drawInstanceBounds"), rendState.drawInstanceBoundsBuffer)
			.Buffer(StringIdConst24("instanceIds"), rendState.instanceIdsBuffer)
			.End());

		computeRecorder->SetBindGroup(0, instancesBindGroup);
		computeRecorder->SetBindGroup(1, drawDataBindGroup);

		computeRecorder->DispatchWorkgroupsIndirect(rendState.fillDispatchArgsBuffer, 0);
	}

	computeRecorder->Complete();
}

void GRIMBaseRenderer::UpdateInstanceBounds_Software(IntermediateState& intermediate)
{
	PROF_EVENT_F();

	// each loop is a Compute shader invocation.

	ArrayCRef<GPUInstanceInfo> instanceInfos = intermediate.instanceInfos;
	Array<GPUInstanceBound>& drawInstanceBounds = intermediate.drawInstanceBounds;

	// Notice: Instance bounds furst must be counted using this code:
	//		const int boundIdx = archetypeId * GRIM_MAX_INSTANCE_LODS + lodIndex;
	//		++drawInstanceBounds[boundIdx].last;
	// 
	// so here we can initialize each bound first and last instance
	// this is pretty much a sorting by counting

	// calculate instance bounds
	int boundFirstIdx = 0;
	for (auto [boundIdx, bound] : arrayEnumerate(drawInstanceBounds))
	{
		if (!bound.last)
		{
			bound = {};
			continue;
		}

		const int first = boundFirstIdx;
		boundFirstIdx += bound.last;

		// bound needs to remember first element
		// 'last' is also becomes an index where we insert sorted instance
		bound.first = bound.last = first;
	}

	static thread_local Array<int> instanceIds(PP_SL);

	// fill instance IDs list
	const int instanceCount = instanceInfos.numElem();
	instanceIds.setNum(instanceCount, false);

	for (int i = 0; i < instanceCount; ++i)
	{
		const GPUInstanceInfo& instInfo = instanceInfos[i];
		const int archetypeId = instInfo.packedArchetypeId & GPUInstanceInfo::ARCHETYPE_MASK;
		const int lodIndex = (instInfo.packedArchetypeId >> GPUInstanceInfo::ARCHETYPE_BITS) & GPUInstanceInfo::LOD_MASK;
		const int boundIdx = archetypeId * GRIM_MAX_INSTANCE_LODS + lodIndex;

		// insert instance
		const int idx = drawInstanceBounds[boundIdx].last;
		++drawInstanceBounds[boundIdx].last;
		instanceIds[idx] = instInfo.instanceId;
	}

	IGPUCommandRecorder* cmdRecorder = intermediate.cmdRecorder;
	IGPUBufferPtr instanceIdsBuffer = intermediate.renderState.instanceIdsBuffer;
	cmdRecorder->WriteBuffer(instanceIdsBuffer, instanceIds.ptr(), sizeof(instanceIds[0]) * instanceIds.numElem(), 0);
}

void GRIMBaseRenderer::UpdateIndirectInstances_Compute(IntermediateState& intermediate)
{
	CGPUScopedDbgGroup g("UpdateIndirect", intermediate.cmdRecorder);
	PROF_EVENT_F();

	GRIMRenderState& rendState = intermediate.renderState;

	IGPUBindGroup* drawDataBindGroup = rendState.bindGroups.indirectDrawData.Get(m_prepareDrawIndirectPipeline,
		Builder<BindGroupDesc>()
		.GroupIndex(1)
		.Buffer(StringIdConst24("drawInstanceBounds"), rendState.drawInstanceBoundsBuffer)
		.Buffer(StringIdConst24("indirectDraws"), rendState.drawInvocationsBuffer)
		.End());

	IGPUComputePassRecorderPtr computeRecorder = intermediate.cmdRecorder->BeginComputePass("UpdateIndirectInstances");
	computeRecorder->SetPipeline(m_prepareDrawIndirectPipeline);
	computeRecorder->SetBindGroup(0, m_updateBindGroup0);
	computeRecorder->SetBindGroup(1, drawDataBindGroup);

	constexpr int GROUP_SIZE = 32;
	const int numBounds = m_drawLodsList.NumSlots();
	computeRecorder->DispatchWorkgroups(numBounds / GROUP_SIZE + 1);
	computeRecorder->Complete();

	// copy draw invocations to readback buffer
	// buffer does not shrink when draw infos are freed, copy only used commands
	const int drawInvocationsSize = m_drawInfos.numElem() * static_cast<int>(sizeof(GPUDrawIndexedIndirectCmd));
	if (drawInvocationsSize > 0)
		intermediate.cmdRecorder->CopyBufferToBuffer(rendState.drawInvocationsBuffer, 0, rendState.drawInvocationsReadbackBuffer, GRIM_GRID_BLOCKS_COUNT_SIZE, drawInvocationsSize);

	if (m_instAllocator.GetGrid().IsEnabled() && rendState.gridBlocksCountBuffer)
		intermediate.cmdRecorder->CopyBufferToBuffer(rendState.gridBlocksCountBuffer, 0, rendState.drawInvocationsReadbackBuffer, 0, GRIM_GRID_BLOCKS_COUNT_SIZE);
}

void GRIMBaseRenderer::UpdateIndirectInstances_Software(IntermediateState& intermediate)
{
	PROF_EVENT_F();

	ArrayCRef<GPUInstanceBound> drawInstanceBounds = intermediate.drawInstanceBounds;
	BitArray& activeDrawInvocations = intermediate.renderState.activeDrawInvocations;

	const int numDrawCommands = m_drawInfos.numElem();
	if (!numDrawCommands)
		return;

	Array<GPUDrawIndexedIndirectCmd>& drawCommands = intermediate.renderState.drawCommands;
	drawCommands.setNum(numDrawCommands, false);
	memset(drawCommands.ptr(), 0, drawCommands.numElem() * sizeof(drawCommands[0]));

	// only the commands filled here have instances
	activeDrawInvocations.reset(false);

	// COMPUTE SHADER REFERENCE: PrepareDrawIndirect
	// Input:
	//		drawInstanceBounds	: buffer<GPUInstanceBound[]>
	// Output:
	//		drawInvocations		: buffer<GPUDrawIndexedIndirectCmd[]>

	FixedArray<int, GRIM_MAX_INSTANCE_LODS> lodInfos;

	auto addDrawCommands = [&](int archetypeIdx) {
		if (!m_drawLodsList(archetypeIdx))
			return;

		const GPULodList& lodList = m_drawLodsList[archetypeIdx];
		if (lodList.firstLodInfo == -1)
			return;

		// fill lod list
		lodInfos.clear();
		for (int lodIdx = lodList.firstLodInfo; lodIdx >= 0 && !lodInfos.isFull(); lodIdx = m_drawLodInfos[lodIdx].next)
			lodInfos.append(lodIdx);

		for (auto const [lodIndex, lodInfoIdx] : arrayEnumerate(lodInfos))
		{
			const GPUInstanceBound& bound = drawInstanceBounds[archetypeIdx * GRIM_MAX_INSTANCE_LODS + lodIndex];
			if (bound.last <= bound.first)
				continue;

			// walk over batches
			const GPULodInfo& lodInfo = m_drawLodInfos[lodInfoIdx];
			for (int batchIdx = lodInfo.firstBatch; batchIdx != -1; batchIdx = m_drawBatchs[batchIdx].next)
			{
				const GPUIndexedBatch& drawBatch = m_drawBatchs[batchIdx];

				GPUDrawIndexedIndirectCmd drawCmd;
				drawCmd.firstIndex = drawBatch.firstIndex;
				drawCmd.indexCount = drawBatch.indexCount;
				drawCmd.firstInstance = bound.first;
				drawCmd.instanceCount = bound.last - bound.first;

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
				intermediate.renderState.dbgStats.drawnInstances += drawCmd.instanceCount;
#endif

				ASSERT_MSG(IsValidDrawInfo(drawBatch.cmdIdx), "Draw archetype might not be present");

				drawCommands[drawBatch.cmdIdx] = drawCmd;
				activeDrawInvocations.setTrue(drawBatch.cmdIdx);
			}
		}
	};

	// archetypes added after the bounds were allocated have no LODs yet
	m_instAllocator.ReadInPortions(drawInstanceBounds.numElem() / GRIM_MAX_INSTANCE_LODS, [&](int first, int end) {
		for (int i = first; i < end; ++i)
			addDrawCommands(i);
	});

	// one upload, a write per command is slow on both CPU and GPU
	intermediate.cmdRecorder->WriteBuffer(intermediate.renderState.drawInvocationsBuffer, drawCommands.ptr(), drawCommands.numElem() * sizeof(drawCommands[0]), 0);
}

static float memBytesToKB(size_t byteCnt)
{
	return byteCnt / 1024.0f;
}

static void WaitDrawInvocationsReadback(const GRIMRenderState& renderState)
{
	while (renderState.drawInvocationsReadbackFuture && !renderState.drawInvocationsReadbackFuture.Wait(0))
	{
		g_renderAPI->Flush();
		Threading::YieldCurrentThread();
	}
}

void GRIMBaseRenderer::PrepareDraw(IGPUCommandRecorder* cmdRecorder, GRIMRenderState& renderState, int maxNumberOfObjects)
{
	PROF_EVENT_F();

	// the state may have been prepared before but not drawn
	WaitDrawInvocationsReadback(renderState);

	DbgValidate();

	renderState.drawFrame = m_drawFrame;

	if (maxNumberOfObjects < 0)
		maxNumberOfObjects = m_instAllocator.GetInstanceCount();

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	renderState.dbgStats = GRIMRenderState::DbgStats{};
	renderState.dbgStats.instances = maxNumberOfObjects;
	renderState.dbgStats.software = IsSoftwareMode(renderState);
#endif

	if (maxNumberOfObjects == 0)
		return;

	const BufferInfo drawInvocationsBufferInfo(sizeof(GPUDrawIndexedIndirectCmd), m_drawInfos.numElem());
	if(!renderState.drawInvocationsBuffer || renderState.drawInvocationsBuffer->GetSize() < drawInvocationsBufferInfo.GetBufferSize())
	{
		renderState.drawInvocationsBuffer = g_renderAPI->CreateBuffer(drawInvocationsBufferInfo, BUFFERUSAGE_INDIRECT | BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_DST | BUFFERUSAGE_COPY_SRC, "DrawInvocations");
		// the readback starts with the grid blocks count
		renderState.drawInvocationsReadbackBuffer = g_renderAPI->CreateBuffer(BufferInfo(1, GRIM_GRID_BLOCKS_COUNT_SIZE + drawInvocationsBufferInfo.GetBufferSize()), BUFFERUSAGE_COPY_DST | BUFFERUSAGE_READ, "DrawInvocationsReadback");
	}

	const BufferInfo instanceIdsBufferInfo(sizeof(int), maxNumberOfObjects);
	if (!renderState.instanceIdsBuffer || instanceIdsBufferInfo.GetBufferSize() > renderState.instanceIdsBuffer->GetSize())
	{
		renderState.instanceIdsBuffer = g_renderAPI->CreateBuffer(instanceIdsBufferInfo, BUFFERUSAGE_VERTEX | BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_DST, "InstanceIds");
	}

	renderState.activeDrawInvocations.resize(m_drawInfos.numElem() + 1);
	renderState.visibleArchetypes.resize(m_drawLodsList.NumSlots() + 1);

	// everything is drawn by default
	renderState.visibleArchetypes.reset(true);
	renderState.activeDrawInvocations.reset(true);

	IntermediateState intermediate{ renderState };
	intermediate.cmdRecorder.Assign(cmdRecorder);	// FIXME: create new and return cmd buffer only?
	intermediate.maxNumberOfObjects = maxNumberOfObjects;

	CGPUScopedDbgGroup dbgPrep("GRIMPrepareDraw", intermediate.cmdRecorder);

	const int numBounds = m_drawLodsList.NumSlots() * GRIM_MAX_INSTANCE_LODS;

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	renderState.dbgStats.gridCells = m_instAllocator.GetGrid().IsEnabled() ? m_instAllocator.GetGrid().GetCells().NumElem() : 0;
	renderState.dbgStats.filterBound = m_instAllocator.GetSyncedInstanceSlotsCount();
#endif

	if (IsSoftwareMode(renderState))
	{
		CollectGridBlocks(intermediate);

		Array<GPUInstanceBound>& drawInstanceBounds = intermediate.drawInstanceBounds;
		drawInstanceBounds.setNum(numBounds, false);
		memset(drawInstanceBounds.ptr(), 0, drawInstanceBounds.numElem() * sizeof(drawInstanceBounds[0]));

		FilterInstances_Software(intermediate);
		VisibilityCullInstances_Software(intermediate);
		UpdateInstanceBounds_Software(intermediate);
		UpdateIndirectInstances_Software(intermediate);
		return;
	}

	const BufferInfo culledInstanceInfosBufferInfo(sizeof(GPUInstanceInfo), intermediate.maxNumberOfObjects);
	if (!renderState.culledInstanceInfosBuffer || renderState.culledInstanceInfosBuffer->GetSize() < culledInstanceInfosBufferInfo.GetBufferSize())
		renderState.culledInstanceInfosBuffer = g_renderAPI->CreateBuffer(culledInstanceInfosBufferInfo, BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_DST, "InstanceInfos");

	const int countBufferSize = sizeof(maIntVec4) * 2;
	if (!renderState.culledInstanceCountBuffer)
		renderState.culledInstanceCountBuffer = g_renderAPI->CreateBuffer(BufferInfo(1, countBufferSize), BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_DST, "InstanceInfosCount");

	const BufferInfo drawInstanceBoundsBufferInfo(sizeof(GPUInstanceBound), numBounds + 1);
	if (!renderState.drawInstanceBoundsBuffer || renderState.drawInstanceBoundsBuffer->GetSize() < drawInstanceBoundsBufferInfo.GetBufferSize())
		renderState.drawInstanceBoundsBuffer = g_renderAPI->CreateBuffer(drawInstanceBoundsBufferInfo, BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_DST, "InstanceBounds");

	if (!renderState.boundFirstIdxBuffer)
		renderState.boundFirstIdxBuffer = g_renderAPI->CreateBuffer(BufferInfo(1, countBufferSize), BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_DST, "BoundFirstIdx");

	cmdRecorder->ClearBuffer(renderState.drawInvocationsBuffer, 0, renderState.drawInvocationsBuffer->GetSize());
	cmdRecorder->ClearBuffer(renderState.boundFirstIdxBuffer, 0, sizeof(int));
	cmdRecorder->ClearBuffer(renderState.drawInstanceBoundsBuffer, 0, renderState.drawInstanceBoundsBuffer->GetSize());
	cmdRecorder->WriteBuffer(renderState.drawInstanceBoundsBuffer, &numBounds, sizeof(int), 0);

	FilterInstances_Compute(intermediate);
	VisibilityCullInstances_Compute(intermediate);
	UpdateInstanceBounds_Compute(intermediate);
	UpdateIndirectInstances_Compute(intermediate);
}

bool GRIMBaseRenderer::IsSoftwareMode() const
{
	// without firstInstance in the indirect commands Draw needs them on the CPU
	return m_drawSettings.forceSoftware || grim_softwareMode.GetBool() || !g_renderAPI->GetCaps().indirectFirstInstanceSupport;
}

void GRIMBaseRenderer::PostPrepareDraw(GRIMRenderState& renderState)
{
	IGPUBufferPtr& drawInvocationsReadbackBuffer = renderState.drawInvocationsReadbackBuffer;
	const int drawInvocationsSize = maMin(m_drawInfos.numElem() * static_cast<int>(sizeof(GPUDrawIndexedIndirectCmd)), drawInvocationsReadbackBuffer ? static_cast<int>(drawInvocationsReadbackBuffer->GetSize()) - GRIM_GRID_BLOCKS_COUNT_SIZE : 0);
	if (IsSoftwareMode(renderState) || renderState.drawFrame != m_drawFrame || drawInvocationsSize <= 0)
	{
		renderState.drawInvocationsReadbackFuture = nullptr;
		return;
	}

	BitArray& activeDrawInvocations = renderState.activeDrawInvocations;
#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	GRIMRenderState::DbgStats& dbgStats = renderState.dbgStats;
#endif

	// read draw invocations
	const bool gridEnabled = m_instAllocator.GetGrid().IsEnabled();
	renderState.drawInvocationsReadbackFuture = drawInvocationsReadbackBuffer->Lock(0, GRIM_GRID_BLOCKS_COUNT_SIZE + drawInvocationsSize, 0);
	renderState.drawInvocationsReadbackFuture.AddCallback([&, drawInvocationsReadbackBuffer, gridEnabled](const FutureResult<BufferMapData>& result) {
		if (result.IsError())
		{
			ASSERT_FAIL("Readback failure: %s", result.GetErrorMessage());
			return;
		}

		ASSERT(result->data);
		const int numIndirectCmds = maMin(static_cast<int>((result->size - GRIM_GRID_BLOCKS_COUNT_SIZE) / sizeof(GPUDrawIndexedIndirectCmd)), activeDrawInvocations.numBits());

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
		if (gridEnabled)
		{
			// GRIMGridBlocksCount
			const int* gridBlocksCount = reinterpret_cast<const int*>(result->data);
			dbgStats.visibleGridBlocks = gridBlocksCount[0];
			dbgStats.testedGridCells = gridBlocksCount[4];
			dbgStats.visibleGridCells = gridBlocksCount[5];
			dbgStats.filterBound = gridBlocksCount[6];
		}
#endif

		GPUDrawIndexedIndirectCmd* drawIndexedCmd = reinterpret_cast<GPUDrawIndexedIndirectCmd*>(reinterpret_cast<ubyte*>(result->data) + GRIM_GRID_BLOCKS_COUNT_SIZE);
		int drawnInstances = 0;
		for (int i = 0; i < numIndirectCmds; ++i)
		{
			activeDrawInvocations.set(i, drawIndexedCmd[i].instanceCount > 0);
			drawnInstances += drawIndexedCmd[i].instanceCount;
		}
		drawInvocationsReadbackBuffer->Unlock();

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
		dbgStats.drawnInstances = drawnInstances;
#endif
	});
}

bool GRIMBaseRenderer::IsSync() const
{
	return m_pendingDeletion.isEmpty() && m_pendingArchetypes.isEmpty() && m_dbgInvalidated == false;
}

void GRIMBaseRenderer::DbgValidate() const
{
#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	if(!grim_dbgValidate.GetBool())
		return;

	CScopedMutex m(s_grimRendererMutex);

	// Check archetypes
	// this ensures that archetypes are correctly set up
	for(int i = 0; i < m_drawLodsList.NumSlots(); ++i)
	{
		if(!m_drawLodsList(i))
			continue;
		
		const int firstLodInfo = m_drawLodsList[i].firstLodInfo;
		if(firstLodInfo == -1)
			continue;

		const int firstBatch = m_drawLodInfos[firstLodInfo].firstBatch;
		if(firstBatch == -1)
		{
			ASSERT_FAIL("No batchs for archetype %d\n", i);
			continue;
		}

		const int cmdIdx = m_drawBatchs[firstBatch].cmdIdx;
		if(cmdIdx == -1)
		{
			ASSERT_FAIL("No cmd for lod %d batch %d of archetype %d\n", firstLodInfo, firstBatch, i);
			continue;
		}

		if(!m_drawInfos[cmdIdx].archetypeInfo)
		{
			ASSERT_FAIL("Missing archetypeInfo lod %d batch %d of archetype %d\n", firstLodInfo, firstBatch, i);
			continue;
		}
	}

	// Check draw commands
	// every batch owns its indirect command: a command shared with another archetype is overwritten
	// by that archetype while it is visible, so the batch disappears depending on the view
	{
		auto archetypeName = [this](GRIMArchetype archetypeId) {
			const EqStringRef name = DbgGetArchetypeName(archetypeId);
			return name.Length() ? name.ToCString() : "?";
		};

		Map<int, int> cmdOwners(PP_SL);		// command index -> batch index
		int numErrors = 0;
		auto reportError = [&numErrors](const EqString& text) {
			if (numErrors++ < 16)
				MsgError("GRIM validate: %s\n", text.ToCString());
		};

		for (int i = 0; i < m_drawLodsList.NumSlots(); ++i)
		{
			if (!m_drawLodsList(i))
				continue;

			int lodNumber = 0;
			for (int lodIdx = m_drawLodsList[i].firstLodInfo; lodIdx != -1 && lodNumber < GRIM_MAX_INSTANCE_LODS; lodIdx = m_drawLodInfos[lodIdx].next, ++lodNumber)
			{
				int numBatches = 0;
				for (int batchIdx = m_drawLodInfos[lodIdx].firstBatch; batchIdx != -1 && numBatches < m_drawBatchs.NumSlots(); batchIdx = m_drawBatchs[batchIdx].next, ++numBatches)
				{
					const int cmdIdx = m_drawBatchs[batchIdx].cmdIdx;
					if (!m_drawInfos.inRange(cmdIdx))
					{
						reportError(EqString::Format("archetype %d (%s) lod %d batch %d has invalid command %d", i, archetypeName(i), lodNumber, batchIdx, cmdIdx));
						continue;
					}

					const DrawInfo& drawInfo = m_drawInfos[cmdIdx];
					if (drawInfo.ownerArchetype != i || drawInfo.batchIdx != batchIdx)
					{
						reportError(EqString::Format("archetype %d (%s) lod %d batch %d: command %d belongs to archetype %d (%s) batch %d, material %s",
							i, archetypeName(i), lodNumber, batchIdx, cmdIdx,
							drawInfo.ownerArchetype, archetypeName(drawInfo.ownerArchetype), drawInfo.batchIdx,
							drawInfo.material ? drawInfo.material->GetName() : "none"));
					}

					auto it = cmdOwners.find(cmdIdx);
					if (it.atEnd())
					{
						cmdOwners.insert(cmdIdx, batchIdx);
						continue;
					}

					reportError(EqString::Format("command %d is shared by batch %d and archetype %d (%s) lod %d batch %d",
						cmdIdx, *it, i, archetypeName(i), lodNumber, batchIdx));
				}

				if (numBatches >= m_drawBatchs.NumSlots())
					reportError(EqString::Format("archetype %d (%s) lod %d: batch list has a cycle", i, archetypeName(i), lodNumber));
			}
		}

		// the check runs every frame, the first report is enough
		if (numErrors)
		{
			MsgError("GRIM validate: %d draw command errors, grim_dbgValidate is turned off\n", numErrors);
			grim_dbgValidate.SetBool(false);
		}
	}

	// Check instances
	// this insures that instances are in sync with archetypes
	for (int i = 0; i < m_instAllocator.GetInstanceSlotsCount(); ++i)
	{
		const GRIMArchetype archetypeId = m_instAllocator.GetInstanceArchetypeId(i);
		if (archetypeId == GRIM_INVALID_ARCHETYPE)
			continue;

		// skip non-initialized instances
		if (!m_instAllocator.GetInstanceIsSync(i))
			continue;

		// check below indicates that instance hasn't been freed but archetype was destroyed
		if(!m_drawLodsList(archetypeId))
		{
			ASSERT_FAIL("Invalid instance %d - Archetype %d is was destroyed", i, archetypeId);
			continue;
		}
		
		// anything that fails below is indication that archetypes hasn't been synchronized.
		if(arrayFindIndex(m_pendingDeletion, archetypeId) != -1)
		{
			ASSERT_FAIL("Invalid instance %d - Archetype %d is pending deletion (IsSync = %d)", i, archetypeId, IsSync());
		}
		else if(arrayFindIndexF(m_pendingArchetypes, [&](const PendingDesc& pending){ return pending.slot == archetypeId; }) != -1)
		{
			ASSERT_FAIL("Invalid instance %d - Archetype %d hasn't been created yet (IsSync = %d)", i, archetypeId, IsSync());
		}
	}
#endif // GRIM_INSTANCES_DEBUG_ENABLED
}


void GRIMBaseRenderer::Draw(GRIMRenderState& renderState, const RenderPassContext& renderPassCtx, const char* dbgPassName)
{
	if (renderState.drawInvocationsBuffer == nullptr || renderState.instanceIdsBuffer == nullptr)
		return;
	
	PROF_EVENT_F();

	// last chance to wait for draw
	WaitDrawInvocationsReadback(renderState);

	const ShaderAPICapabilities& caps = g_renderAPI->GetCaps();
	const bool useIndirectDraw = caps.indirectFirstInstanceSupport;
	const bool useMultiDraw = caps.multiDrawIndexedIndirectSupport && !grim_dbgMultiDrawOff.GetBool();

	// draw infos added after PrepareDraw have no commands in the indirect buffer
	const int numDrawCmds = maMin(maMin(m_drawInfos.numElem(), renderState.activeDrawInvocations.numBits()),
		useIndirectDraw ? static_cast<int>(renderState.drawInvocationsBuffer->GetSize() / sizeof(GPUDrawIndexedIndirectCmd)) : renderState.drawCommands.numElem());

	renderState.drawInfoLinkList.clear();
	renderState.drawInfoLinkList.reserve(numDrawCmds + 1);
	renderState.drawInfoLinkList.append(GRIMRenderState::ListItm{}); // store end element in this array

	const bool validationOn = g_renderAPI->IsDeviceValidationActive();

	thread_local Map<uint64, int> drawInfosByMaterial(PP_SL);
	drawInfosByMaterial.clear();

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	const bool dbgCollectStats = DbgIsDrawStatsEnabled();
	int numRejectedCmds = 0;
	int numDrawnArchetypes = 0;
	thread_local BitArray dbgDrawnArchetypes(PP_SL);
	if (dbgCollectStats)
	{
		dbgDrawnArchetypes.resize(m_drawLodsList.NumSlots() + 1);
		dbgDrawnArchetypes.reset(false);
	}
#endif

	GRIMArchetype countedArchetype = GRIM_INVALID_ARCHETYPE;
	bool hasInstances = false;
	for (int i = 0; i < numDrawCmds; ++i)
	{
		if (!renderState.activeDrawInvocations[i])
			continue;

		if (!IsValidDrawInfo(i))
			continue;

		const DrawInfo& drawInfo = m_drawInfos[i];
		if (!renderState.visibleArchetypes[drawInfo.ownerArchetype])
			continue;

		// do not draw anything if no instances referencing this archetype
		// (commands of one archetype are contiguous)
		if (countedArchetype != drawInfo.ownerArchetype)
		{
			countedArchetype = drawInfo.ownerArchetype;
			hasInstances = m_instAllocator.GetInstanceCount(countedArchetype) > 0;
		}
		if (!hasInstances)
			continue;

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
		if(m_dbgHiddenArchetypes[drawInfo.ownerArchetype])
			continue;
#endif
		IMaterial* material = drawInfo.material;
		IMaterial* originalMaterial = material;
		if (renderPassCtx.beforeMaterialSetup)
			material = renderPassCtx.beforeMaterialSetup(material);

		if (!material)
		{
#ifdef GRIM_INSTANCES_DEBUG_ENABLED
			++numRejectedCmds;
#endif
			continue;
		}

		if(m_drawSettings.waitForMaterials || drawInfo.material->GetState() == MATERIAL_LOAD_NEED_LOAD)
		{
			g_matSystem->QueueLoading(drawInfo.material);
			if (m_drawSettings.waitForMaterials)
				drawInfo.material->WaitForLoading();
		}

		// the pipeline is set up from one material of the group, a loading one would drop the entire group
		if (drawInfo.material->GetState() == MATERIAL_LOAD_INQUEUE)
		{
			if (renderState.notLoadedMaterials)
				renderState.notLoadedMaterials->append(drawInfo.material);
			continue;
		}

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
		const char* onlyMaterialName = grim_dbgOnlyMaterial.GetString();
		if (*onlyMaterialName)
		{
			if (CString::CompareCaseIns(originalMaterial->GetName(), onlyMaterialName))
				continue;
		}
#endif

		const MeshInstanceFormatRef& meshInstFormat = drawInfo.archetypeInfo->meshInstFormat;

		// groups are drawn in the order of the key: its upper bits keep the groups with the same
		// pipeline together, the change of the pipeline is the most expensive part of the draw
		uint pipelineKey = material->GetPipelineKey();
		pipelineKey = pipelineKey * 31 + meshInstFormat.formatId;
		pipelineKey = pipelineKey * 31 + meshInstFormat.usedLayoutBits;
		pipelineKey = pipelineKey * 31 + drawInfo.primTopology;
		pipelineKey ^= pipelineKey >> 16;

		// alpha tested groups are drawn last: discard delays their depth write,
		// so the opaque geometry should hide their pixels first (matters the most on tiled GPUs)
		// Transparent groups are blended with all of them
		pipelineKey &= 0x3fff;
		if (originalMaterial->GetFlags() & MATERIAL_FLAG_ALPHATESTED)
			pipelineKey |= 0x4000;
		if (originalMaterial->GetFlags() & MATERIAL_FLAG_TRANSPARENT)
			pipelineKey |= 0x8000;

		uint64 materialId = 0;
		if (renderState.drawCallMaterialGroupByFlags == 0 || (renderState.drawCallMaterialGroupByFlags & originalMaterial->GetFlags()))
			materialId += reinterpret_cast<uint64>(originalMaterial);
		else
			materialId += reinterpret_cast<uint64>(material);
		materialId *= 31;
		materialId += meshInstFormat.formatId;
		materialId *= 31;
		materialId += meshInstFormat.usedLayoutBits;
		materialId *= 31;
		materialId += drawInfo.primTopology;
		materialId = (static_cast<uint64>(pipelineKey) << 48) | (materialId & 0xffffffffffffull);

		auto it = drawInfosByMaterial.find(materialId);
		if (it.atEnd())
			it = drawInfosByMaterial.insert(materialId, 0); // insert list end

		*it = renderState.drawInfoLinkList.append(GRIMRenderState::ListItm{ (uint16)i, (uint16)*it }); // link to last element

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
		if (dbgCollectStats && !dbgDrawnArchetypes[drawInfo.ownerArchetype])
		{
			dbgDrawnArchetypes.set(drawInfo.ownerArchetype, true);
			++numDrawnArchetypes;
		}
#endif
	}

	thread_local Array<int> groupCmds(PP_SL);

	renderPassCtx.recorder->DbgPushGroup("GRIMDraw");
	int numDrawCalls = 0;
	for (auto it = drawInfosByMaterial.begin(); !it.atEnd(); ++it)
	{
		// the list is linked from the last added draw info, so collect it in ascending command order
		groupCmds.clear();
		for (GRIMRenderState::ListItm litem = renderState.drawInfoLinkList[*it]; litem.id != USHRT_MAX; litem = renderState.drawInfoLinkList[litem.next])
			groupCmds.append(litem.id);

		const int numGroupCmds = groupCmds.numElem();
		for (int i = 0; i < numGroupCmds / 2; ++i)
			QuickSwap(groupCmds[i], groupCmds[numGroupCmds - 1 - i]);

		// pipeline is set up from the list head (the last added draw info)
		const DrawInfo& setupDrawInfo = m_drawInfos[groupCmds[numGroupCmds - 1]];
		const ArchetypeInfo& setupArchetypeInfo = setupDrawInfo.archetypeInfo.Ref();

		if (!g_matSystem->SetupMaterialPipeline(setupDrawInfo.material, nullptr, setupDrawInfo.primTopology, setupArchetypeInfo.meshInstFormat, renderPassCtx, this))
			continue;

		const ArchetypeInfo* boundArchetypeInfo = nullptr;
		for (int i = 0; i < numGroupCmds; )
		{
			const int firstCmdIdx = groupCmds[i];
			const DrawInfo& drawInfo = m_drawInfos[firstCmdIdx];
			const ArchetypeInfo& archetypeInfo = drawInfo.archetypeInfo.Ref();

			// Commands of one archetype are contiguous, so following commands of the group can join the multi-draw.
			// Commands between them belong to other groups and may only be included
			// when the readback confirmed they have no instances to draw.
			int lastCmdIdx = firstCmdIdx;
			for (++i; useMultiDraw && i < numGroupCmds; ++i)
			{
				const int nextCmdIdx = groupCmds[i];
				if (m_drawInfos[nextCmdIdx].ownerArchetype != drawInfo.ownerArchetype)
					break;

				bool emptyGap = true;
				for (int j = lastCmdIdx + 1; j < nextCmdIdx && emptyGap; ++j)
					emptyGap = !renderState.activeDrawInvocations[j];

				if (!emptyGap)
					break;

				lastCmdIdx = nextCmdIdx;
			}

			if (boundArchetypeInfo != &archetypeInfo)
			{
				for (int vsi = 0; vsi < archetypeInfo.vertexBuffers.numElem(); ++vsi)
				{
					if (archetypeInfo.instanceStreamId == vsi)
						renderPassCtx.recorder->SetVertexBuffer(vsi, renderState.instanceIdsBuffer);
					else
						renderPassCtx.recorder->SetVertexBufferView(vsi, archetypeInfo.vertexBuffers[vsi]);
				}
				renderPassCtx.recorder->SetIndexBufferView(archetypeInfo.indexBuffer, archetypeInfo.indexFormat);
				boundArchetypeInfo = &archetypeInfo;
			}

			const int numCmds = lastCmdIdx - firstCmdIdx + 1;
			const int cmdOffset = static_cast<int>(sizeof(GPUDrawIndexedIndirectCmd)) * firstCmdIdx;

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
			if (validationOn)
				renderPassCtx.recorder->DbgAddMarker(EqString::Format("draw arch %d (mtl %s) (lod %d) (cmds %d) (cnt %d)", drawInfo.ownerArchetype, drawInfo.material->GetName(), drawInfo.lodNumber, numCmds, m_instAllocator.GetInstanceCount(drawInfo.ownerArchetype)));
#endif

			if (!useIndirectDraw)
			{
				const GPUDrawIndexedIndirectCmd& drawCmd = renderState.drawCommands[firstCmdIdx];
				renderPassCtx.recorder->DrawIndexed(drawCmd.indexCount, drawCmd.firstIndex, drawCmd.instanceCount, drawCmd.baseVertex, drawCmd.firstInstance);
			}
			else if (numCmds > 1)
				renderPassCtx.recorder->MultiDrawIndexedIndirect(renderState.drawInvocationsBuffer, cmdOffset, numCmds, nullptr, 0);
			else
				renderPassCtx.recorder->DrawIndexedIndirect(renderState.drawInvocationsBuffer, cmdOffset);
			++numDrawCalls;
		}
	}
	renderPassCtx.recorder->DbgPopGroup();

#ifdef GRIM_INSTANCES_DEBUG_ENABLED
	if (dbgCollectStats)
	{
		CScopedMutex m(s_grimRendererMutex);

		DbgDrawStats stats;
		stats.state = &renderState;
		stats.viewName = renderState.dbgName;
		stats.passName = dbgPassName;
		stats.prepare = renderState.dbgStats;
		stats.drawCommands = renderState.drawInfoLinkList.numElem() - 1;
		stats.rejectedCommands = numRejectedCmds;
		stats.materials = drawInfosByMaterial.size();
		stats.drawCalls = numDrawCalls;
		stats.archetypes = numDrawnArchetypes;
		stats.drawnArchetypes = dbgDrawnArchetypes;
		m_dbgDrawStats.append(stats);
	}
#endif
}


static GRIMArchetype s_highlightArchetype = -1;
static GRIMBaseRenderer* s_inspectedRenderer = nullptr;
static const GRIMRenderState* s_selectedDrawState = nullptr;	// Draw call selected in the Draws table
static const char* s_selectedDrawPass = nullptr;

GRIMArchetype GRIMInstanceDebug::GetHighlightArchetype()
{
	return s_highlightArchetype;
}

GRIMBaseRenderer* GRIMInstanceDebug::GetInspectedRenderer()
{
	return s_inspectedRenderer;
}

EqString GRIMInstanceDebug::GetInstanceDebugText(GRIMBaseRenderer& renderer, int instanceId)
{
	const GRIMBaseInstanceAllocator::Instance& inst = renderer.m_instAllocator.m_instances[instanceId];
	return EqString::Format(
		"Inst %d\n"
		"Arch %d\n"
		"GrpMask %d\n" 
		"CompIds %d %d %d %d %d %d %d %d\n",
		instanceId, 
		inst.archetype,
		inst.groupMask,
		inst.root.components[0], inst.root.components[1], inst.root.components[2], inst.root.components[3],
		inst.root.components[4], inst.root.components[5], inst.root.components[6], inst.root.components[7]
	);
}

void GRIMInstanceDebug::DrawUI(GRIMBaseRenderer& renderer)
{
#if defined(IMGUI_ENABLED) && defined(GRIM_INSTANCES_DEBUG_ENABLED)
	CScopedMutex m(s_grimRendererMutex);

	s_inspectedRenderer = &renderer;
	Atomic::Store(renderer.m_dbgUIDrawFrame, renderer.m_drawFrame);

	GRIMBaseInstanceAllocator& instances = renderer.m_instAllocator;
	BitArray& hiddenArchetypes = renderer.m_dbgHiddenArchetypes;
	Array<EqStringRef> archetypeNames(PP_SL);
	Array<GRIMArchetype> sortedArchetypes(PP_SL);

	sortedArchetypes.reserve(renderer.m_drawLodsList.NumElem());
	archetypeNames.setNum(renderer.m_drawLodsList.NumSlots());
	for(int i = 0; i < renderer.m_drawLodsList.NumSlots(); ++i)
	{
		// new archetypes are shown after the next SyncArchetypes
		if(renderer.m_drawLodsList(i) && i < hiddenArchetypes.numBits())
			sortedArchetypes.append(i);
		archetypeNames[i] = renderer.DbgGetArchetypeName(i);
	}

	int usedArchetypes = 0;
	int maxInst = 0;
	for (auto it = instances.m_archetypeRefCount.begin(); !it.atEnd(); ++it)
	{
		usedArchetypes += it.value() > 0;
		maxInst = maMax(maxInst, *it);
	}

	ImGui::Checkbox("Show Instance Ids", &renderer.m_drawSettings.dbgDrawIndices);
	ImGui::SameLine();

	bool softwareMode = grim_softwareMode.GetBool();
	if(ImGui::Checkbox("Software mode override", &softwareMode))
		grim_softwareMode.SetBool(softwareMode);
	ImGui::SameLine();
	if(ImGui::Button("Invalidate all data"))
	{
		instances.DbgInvalidateAllData();
		renderer.DbgInvalidateAllData();
	}

	if(ImGui::CollapsingHeader("Statistics"))
	{
		ImGui::TextDisabled("Archetypes: %d (in use %d)", renderer.m_drawLodsList.NumElem(), usedArchetypes);
		ImGui::TextDisabled("Instances: %d (%d slots)", instances.m_instances.numElem() - instances.m_freeIndices.numElem() - 1, instances.m_instances.numElem());
		ImGui::TextDisabled("Buffer ref updates: %u", instances.m_buffersUpdated);

		int frameDrawCalls = 0;
		int frameMaterials = 0;
		for (const GRIMBaseRenderer::DbgDrawStats& stats : renderer.m_dbgLastDrawStats)
		{
			frameDrawCalls += stats.drawCalls;
			frameMaterials += stats.materials;
		}
		ImGui::TextDisabled("Frame: %d GRIM draws, %d materials, %d draw calls", renderer.m_dbgLastDrawStats.numElem(), frameMaterials, frameDrawCalls);

		ImGui::TextDisabled(" %d draw infos: %.2f KB", renderer.m_numDrawInfos, memBytesToKB(renderer.m_drawInfos.numElem() * sizeof(GRIMBaseRenderer::DrawInfo)));
		ImGui::TextDisabled(" %d batchs: %.2f KB", renderer.m_drawBatchs.NumElem(), memBytesToKB(renderer.m_drawBatchs.NumSlots() * sizeof(renderer.m_drawBatchs[0])));
		ImGui::TextDisabled(" %d lod infos: %.2f KB", renderer.m_drawLodInfos.NumElem(), memBytesToKB(renderer.m_drawLodInfos.NumSlots() * sizeof(renderer.m_drawLodInfos[0])));
		ImGui::TextDisabled(" %d lod lists: %.2f KB", renderer.m_drawLodsList.NumElem(), memBytesToKB(renderer.m_drawLodsList.NumSlots() * sizeof(renderer.m_drawLodsList[0])));

		const GRIMSpatialGrid& grid = instances.GetGrid();
		if (grid.IsEnabled())
		{
			const GRIMSpatialGrid::CellPool& gridCells = grid.GetCells();
			const GRIMSpatialGrid::InstanceBlockPool& gridBlocks = grid.GetInstanceBlocks();
			ImGui::TextDisabled("Grid: %.1f m cells, %d cells (%d slots): %.2f KB, %d unbounded instances, max half extent %.1f m", grid.GetCellSize(), gridCells.NumElem(), gridCells.NumSlots(), memBytesToKB(gridCells.NumSlots() * sizeof(GRIMSpatialGrid::Cell)), gridCells[0].count, grid.GetMaxHalfExtent());
			ImGui::TextDisabled(" %d instance blocks (%d slots): %.2f KB", gridBlocks.NumElem(), gridBlocks.NumSlots(), memBytesToKB(gridBlocks.NumSlots() * sizeof(GRIMSpatialGrid::InstanceBlock)));
		}
		else
		{
			ImGui::TextDisabled("Grid: off");
		}
	}

	if (ImGui::CollapsingHeader("Draws"))
	{
		// GRIM Draw calls of the last frame in call order; the view columns come from its PrepareDraw
		constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
		// a selected row shows only the archetypes of its call in the archetype list
		ImGui::TextDisabled("Click a row to list the archetypes drawn by the call");
		if (ImGui::BeginTable("##grimDraws", 12, tableFlags))
		{
			ImGui::TableSetupColumn("View");
			ImGui::TableSetupColumn("Pass");
			ImGui::TableSetupColumn("Instances");
			ImGui::TableSetupColumn("Cells vis/tested/all");
			ImGui::TableSetupColumn("Blocks");
			ImGui::TableSetupColumn("Filter bound");
			ImGui::TableSetupColumn("Drawn");
			ImGui::TableSetupColumn("Commands");
			ImGui::TableSetupColumn("Rejected");
			ImGui::TableSetupColumn("Materials");
			ImGui::TableSetupColumn("Draw calls");
			ImGui::TableSetupColumn("Archetypes");
			ImGui::TableHeadersRow();

			const GRIMRenderState* prevState = nullptr;
			for (int drawIdx = 0; drawIdx < renderer.m_dbgLastDrawStats.numElem(); ++drawIdx)
			{
				const GRIMBaseRenderer::DbgDrawStats& stats = renderer.m_dbgLastDrawStats[drawIdx];
				const GRIMRenderState::DbgStats& prep = stats.prepare;
				const bool sameView = stats.state == prevState;
				prevState = stats.state;

				ImGui::TableNextRow();
				ImGui::TableNextColumn();

				const bool selected = stats.state == s_selectedDrawState && stats.passName == s_selectedDrawPass;
				// the stats arrays are swapped every frame, the ID must not depend on the element address
				ImGui::PushID(drawIdx);
				if (ImGui::Selectable("##drawRow", selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
				{
					s_selectedDrawState = selected ? nullptr : stats.state;
					s_selectedDrawPass = selected ? nullptr : stats.passName;
				}
				ImGui::PopID();
				ImGui::SameLine();

				if (!sameView)
				{
					if (stats.viewName)
						ImGui::TextUnformatted(stats.viewName);
					else
						ImGui::Text("%p", stats.state);
					if (prep.software)
					{
						ImGui::SameLine();
						ImGui::TextDisabled("(SW)");
					}
				}

				ImGui::TableNextColumn();
				ImGui::TextUnformatted(stats.passName ? stats.passName : "-");

				ImGui::TableNextColumn();
				if (!sameView)
					ImGui::Text("%d", prep.instances);

				ImGui::TableNextColumn();
				if (!sameView)
				{
					if (prep.gridCells > 0)
						ImGui::Text("%d / %d / %d", prep.visibleGridCells, prep.testedGridCells, prep.gridCells);
					else
						ImGui::TextDisabled("off");
				}

				ImGui::TableNextColumn();
				if (!sameView && prep.gridCells > 0)
					ImGui::Text("%d", prep.visibleGridBlocks);

				ImGui::TableNextColumn();
				if (!sameView)
					ImGui::Text("%d", prep.filterBound);

				ImGui::TableNextColumn();
				if (!sameView)
					ImGui::Text("%d", prep.drawnInstances);

				ImGui::TableNextColumn();
				ImGui::Text("%d", stats.drawCommands);
				ImGui::TableNextColumn();
				ImGui::Text("%d", stats.rejectedCommands);
				ImGui::TableNextColumn();
				ImGui::Text("%d", stats.materials);
				ImGui::TableNextColumn();
				ImGui::Text("%d", stats.drawCalls);
				ImGui::TableNextColumn();
				ImGui::Text("%d", stats.archetypes);
			}
			ImGui::EndTable();
		}
	}

	if (ImGui::CollapsingHeader("Components"))
	{
		for (int i = 0; i < GRIM_INSTANCE_MAX_COMPONENTS; ++i)
		{
			GRIMBaseComponentPool* compPool = instances.m_componentPools[i];
			if (!compPool)
				continue;

			EqString str = EqString::Format("%d/%d", compPool->NumElem(), compPool->GetPoolSize());
			ImGui::ProgressBar((float)compPool->NumElem() / (float)compPool->GetPoolSize(), ImVec2(0.f, 0.f), str);
			ImGui::SameLine();
			ImGui::TextDisabled(" %s: %.2f KB (GPU %.2f KB)", compPool->GetName().ToCString(), memBytesToKB(compPool->GetItemSize() * compPool->NumSlots()), memBytesToKB(compPool->GetItemSize() * compPool->GetPoolSize()));
		}
	}

	static char archetypeFilter[128] = {0};
	ImGui::SetNextItemWidth(ImGuiScaled(170));
	ImGui::InputText("Filter", archetypeFilter, sizeof(archetypeFilter));
	ImGui::SameLine();

	if(ImGui::Button("Hide all"))
		hiddenArchetypes.reset(true);
	ImGui::SameLine();
	if(ImGui::Button("Show all"))
		hiddenArchetypes.reset(false);

	static bool sortByCount = true;
	ImGui::Checkbox("Sort by count", &sortByCount);
	ImGui::SameLine();
	if(sortByCount)
	{
		arraySort(sortedArchetypes, [&](const int archA, const int archB) {
			return instances.m_archetypeRefCount[archB] - instances.m_archetypeRefCount[archA];
		});
	}

	static bool showAllArchetypes = false;
	ImGui::Checkbox("Show all archetypes", &showAllArchetypes);
	ImGui::SameLine();

	// archetypes drawn by the selected Draw call or by all calls of the last frame
	BitArray drawnArchetypes(PP_SL);
	const GRIMBaseRenderer::DbgDrawStats* selectedDraw = nullptr;
	for (const GRIMBaseRenderer::DbgDrawStats& stats : renderer.m_dbgLastDrawStats)
	{
		if (stats.state == s_selectedDrawState && stats.passName == s_selectedDrawPass)
			selectedDraw = &stats;
	}

	if (selectedDraw)
	{
		drawnArchetypes = selectedDraw->drawnArchetypes;
	}
	else
	{
		for (const GRIMBaseRenderer::DbgDrawStats& stats : renderer.m_dbgLastDrawStats)
		{
			if (drawnArchetypes.numBits() < stats.drawnArchetypes.numBits())
				drawnArchetypes.resize(stats.drawnArchetypes.numBits());
			for (int i = 0; i < stats.drawnArchetypes.numBits(); ++i)
			{
				if (stats.drawnArchetypes[i])
					drawnArchetypes.set(i, true);
			}
		}
	}

	static bool showOnScreen = false;
	ImGui::Checkbox("Show drawn", &showOnScreen);
	ImGui::SameLine();
	if (selectedDraw)
	{
		ImGui::TextDisabled("by %s / %s", selectedDraw->viewName ? selectedDraw->viewName : "?", selectedDraw->passName ? selectedDraw->passName : "-");
		ImGui::SameLine();
		if (ImGui::SmallButton("All draws"))
		{
			s_selectedDrawState = nullptr;
			s_selectedDrawPass = nullptr;
		}
	}
	else
	{
		ImGui::TextDisabled("by all draws");
	}

	static bool detailsOpen = false;
	if(!detailsOpen)
		s_highlightArchetype = -1;

	EqString instName;
	for (const GRIMArchetype archetypeId : sortedArchetypes)
	{
		const int instCount = instances.m_archetypeRefCount[archetypeId];
		if(instCount == 0 && !showAllArchetypes)
			continue;

		// material loading flags
		bool allMaterialsLoaded = true;
		bool materialIsRendered = true;
		{
			const GRIMBaseRenderer::GPULodList& lodList = renderer.m_drawLodsList[archetypeId];

			for (int lodIdx = lodList.firstLodInfo; lodIdx != -1; lodIdx = renderer.m_drawLodInfos[lodIdx].next)
			{
				const GRIMBaseRenderer::GPULodInfo& lodInfo = renderer.m_drawLodInfos[lodIdx];
				int nBatch = 0;
				for (int batchIdx = lodInfo.firstBatch; batchIdx != -1; batchIdx = renderer.m_drawBatchs[batchIdx].next)
				{
					const GRIMBaseRenderer::GPUIndexedBatch& batch = renderer.m_drawBatchs[batchIdx];
					const GRIMBaseRenderer::DrawInfo& drawInfo = renderer.m_drawInfos[batch.cmdIdx];
					
					if (g_matSystem->GetFrameId() - 60 > drawInfo.material->GetLastBoundFrameId())
						materialIsRendered = false;

					if (drawInfo.material->GetState() != MATERIAL_LOAD_OK)
						allMaterialsLoaded = false;
				}
			}
		}

		const bool archetypeVisibleOnScreen = archetypeId < drawnArchetypes.numBits() && drawnArchetypes[archetypeId];
		if(!archetypeVisibleOnScreen && showOnScreen)
			continue;
		
		EqString str = EqString::Format("[%d] %d %s%s%s", 
			instCount, archetypeId, archetypeId != -1 ? archetypeNames[archetypeId] : "<invalid>",
			allMaterialsLoaded ? "" : " <MAT LOAD ERR>",
			materialIsRendered ? "" : " <DRAW ERR>");
		if(*archetypeFilter != 0)
		{
			if(str.Find(archetypeFilter) == -1)
				continue;
		}

		const bool hasDrawErrors = !allMaterialsLoaded || !materialIsRendered;

		if (hasDrawErrors)
			ImGui::PushStyleColor(ImGuiCol_FrameBg, (ImVec4)ImColor::HSV(0, 0.9f, 0.5f));
		
		if(!archetypeVisibleOnScreen || hasDrawErrors)
			ImGui::PushStyleColor(ImGuiCol_PlotHistogram, (ImVec4)ImColor::HSV(0, 0.9f, 0.9f));

		ImGui::ProgressBar(instCount / (float)maxInst, ImVec2(0.f, 0.f), str);
		ImGui::SameLine();

		if(!archetypeVisibleOnScreen || hasDrawErrors)
			ImGui::PopStyleColor();

		if(hasDrawErrors)
			ImGui::PopStyleColor();

		if(!detailsOpen && ImGui::IsItemHovered())
			s_highlightArchetype = archetypeId;
		
		bool visible = !hiddenArchetypes[archetypeId];
		if(ImGui::Checkbox(EqString::Format("##ar_vis_%d", archetypeId), &visible))
		{
			hiddenArchetypes.set(archetypeId, !visible);
		}
		ImGui::SameLine();
		
		ImGui::PushID(archetypeId);
		if(ImGui::Button("Details"))
		{
			detailsOpen = true;
			s_highlightArchetype = archetypeId;
			// TODO: show batch count, materials, buffers etc
		}
		ImGui::PopID();
	}

	// End is called even when Begin returns false (collapsed window)
	const bool detailsWindow = detailsOpen;
	if(detailsWindow && ImGui::Begin("GRIM Archetype details", &detailsOpen))
	{
		Set<IMaterial*> materials(PP_SL);

		static const char* s_primTopologyNames[] = {
			"PRIM_POINTS",
			"PRIM_LINES",
			"PRIM_LINE_STRIP",
			"PRIM_TRIANGLES",
			"PRIM_TRIANGLE_STRIP",
		};

		static const char* s_materialState[] = {
			"LOAD_ERROR", // == -1
			"LOAD_NEED_LOAD",
			"LOAD_OK",
			"LOAD_INQUEUE",
		};

		ImGui::Text("Archetype llid=%d", s_highlightArchetype);
		const GRIMBaseRenderer::GPULodList& lodList = renderer.m_drawLodsList[s_highlightArchetype];
		{
			int nLod = 0;
			for (int lodIdx = lodList.firstLodInfo; lodIdx != -1; lodIdx = renderer.m_drawLodInfos[lodIdx].next)
			{
				const GRIMBaseRenderer::GPULodInfo& lodInfo = renderer.m_drawLodInfos[lodIdx];
				if (ImGui::TreeNode(&lodInfo, "Lod %d (llid=%d)", nLod, lodIdx))
				{
					int nBatch = 0;
					for (int batchIdx = lodInfo.firstBatch; batchIdx != -1; batchIdx = renderer.m_drawBatchs[batchIdx].next)
					{
						const GRIMBaseRenderer::GPUIndexedBatch& batch = renderer.m_drawBatchs[batchIdx];
						if (ImGui::TreeNode(&batch, "Batch %d (llid=%d)", nBatch, batchIdx))
						{
							const GRIMBaseRenderer::DrawInfo& drawInfo = renderer.m_drawInfos[batch.cmdIdx];
							ImGui::TextDisabled("Indices Start: %d Count: %d", batch.firstIndex, batch.indexCount);
							ImGui::TextDisabled("Indirect Draw Idx %d", batch.cmdIdx);
							ImGui::TextDisabled("Prim Topology %s", s_primTopologyNames[drawInfo.primTopology]);
							ImGui::TextDisabled("Material %s [%s]", drawInfo.material->GetName(), s_materialState[drawInfo.material->GetState() + 1]);
							ImGui::TreePop();
						}
						++nBatch;
					}
					ImGui::TreePop();
				}
				++nLod;
			}
		}
		
		if (ImGui::CollapsingHeader("Information"))
		{
			GRIMBaseRenderer::ArchetypeInfo::PTR_T archetypeInfo;
			int maxBatchesPerLod = 0;
			int totalLods = 0;
			for (int lodIdx = lodList.firstLodInfo; lodIdx != -1; lodIdx = renderer.m_drawLodInfos[lodIdx].next)
			{
				int numBatches = 0;
				const GRIMBaseRenderer::GPULodInfo& lodInfo = renderer.m_drawLodInfos[lodIdx];
				for (int batchIdx = lodInfo.firstBatch; batchIdx != -1; batchIdx = renderer.m_drawBatchs[batchIdx].next)
				{
					const GRIMBaseRenderer::DrawInfo& drawInfo = renderer.m_drawInfos[renderer.m_drawBatchs[batchIdx].cmdIdx];

					materials.insert(drawInfo.material);
					++numBatches;
					if (!archetypeInfo)
						archetypeInfo = drawInfo.archetypeInfo;
				}
				maxBatchesPerLod = maMax(maxBatchesPerLod, numBatches);
				++totalLods;
			}

			if (archetypeInfo)
			{
				ImGui::Text("Archetype %d '%s'", s_highlightArchetype, archetypeInfo->name.ToCString());
				ImGui::Text("Vertex buffers: %d", archetypeInfo->vertexBuffers.numElem());
				ImGui::Text("FVF: %s (%d)", archetypeInfo->meshInstFormat.name, archetypeInfo->meshInstFormat.formatId);
				ImGui::Text("Skinning supported: %d", archetypeInfo->skinningSupport);
				ImGui::Text("LOD count: %d", totalLods);
				ImGui::Text("Max batches per lod: %d", maxBatchesPerLod);
				ImGui::Text("Materials used:");
				for (auto it = materials.begin(); !it.atEnd(); ++it)
					ImGui::Text(" - %s [%s]", it.key()->GetName(), s_materialState[it.key()->GetState() + 1]);
			}
			else
			{
				ImGui::Text("Invalid archetype %d", s_highlightArchetype);
			}
		}
	}

	if (detailsWindow)
		ImGui::End();
#endif // IMGUI_ENABLED
}