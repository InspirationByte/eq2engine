//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2024
//////////////////////////////////////////////////////////////////////////////////
// Description: Tracy GPU profiling for the NVRHI renderer backends
//////////////////////////////////////////////////////////////////////////////////

#include <vulkan/vulkan.h>
#include <tracy/TracyVulkan.hpp>
#if defined(_WIN32)
#include <d3d12.h>
#include <tracy/TracyD3D12.hpp>
#endif

#include "core/core_common.h"
#include "core/ConVar.h"

#include "NVRHITracy.h"

#ifdef NVRHI_TRACY_PROFILER

tracy::VkCtx* g_nvrhiTracyGpuCtx = nullptr;
tracy::D3D12QueueCtx* g_nvrhiTracyD3D12Ctx = nullptr;
DECLARE_CVAR_F(nvrhi_profiling);

// sends the recorded GPU timestamps to the profiler; only the timestamps available on the
// GPU are read, the pending ones are collected by a later call
void NVRHITracyCollect()
{
	if (nvrhi_profiling.GetBool())
	{
		if (g_nvrhiTracyGpuCtx != nullptr)
			TracyVkCollectHost(g_nvrhiTracyGpuCtx);
#if defined(_WIN32)
		if (g_nvrhiTracyD3D12Ctx != nullptr)
			TracyD3D12Collect(g_nvrhiTracyD3D12Ctx);
#endif
	}
}

// interns a dynamic zone name as a source location; the strings live for the process
// lifetime because the profiler reads them through the pointer after the event is queued
// (string transfer query)
static tracy::SourceLocationData* NVRHITracyInternSrcLoc(const char* name)
{
	struct SLCacheEntry
	{
		EqString						label;
		tracy::SourceLocationData*		srcLoc{ nullptr };
	};

	static Threading::CEqMutex		s_internMutex;
	static Map<uint, SLCacheEntry>	s_internedSrcLocs{ PP_SL };

	Threading::CScopedMutex m(s_internMutex);

	const uint nameHash = StringId(name, true);
	SLCacheEntry& entry = s_internedSrcLocs[nameHash];
	if (entry.srcLoc == nullptr)
	{
		entry.label = name;
		entry.srcLoc = new tracy::SourceLocationData{ entry.label.ToCString(), "NVRHI GPU", "NVRHI", 0, 0 };
	}
	else
	{
		ASSERT_MSG(entry.label.CompareCaseIns(name) == 0, "Tracy GPU zone name hash collision");
	}

	return entry.srcLoc;
}

CNVRHITracyGpuScope::CNVRHITracyGpuScope(nvrhi::ICommandList* cmdList, const char* name)
{
	if (cmdList == nullptr || name == nullptr || name[0] == '\0')
		return;

	// the scope of the active renderer API is created from its profiler context
	if (g_nvrhiTracyGpuCtx != nullptr && nvrhi_profiling.GetBool())
	{
		VkCommandBuffer cmdBuf = cmdList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer);
		if (cmdBuf != VK_NULL_HANDLE)
			m_vkScope = new tracy::VkCtxScope(g_nvrhiTracyGpuCtx, NVRHITracyInternSrcLoc(name), cmdBuf, true);
	}
#if defined(_WIN32)
	else if (g_nvrhiTracyD3D12Ctx != nullptr && nvrhi_profiling.GetBool())
	{
		ID3D12GraphicsCommandList* d3d12CmdList = cmdList->getNativeObject(nvrhi::ObjectTypes::D3D12_GraphicsCommandList);
		if (d3d12CmdList != nullptr)
			m_d3d12Scope = new tracy::D3D12ZoneScope(g_nvrhiTracyD3D12Ctx, d3d12CmdList, NVRHITracyInternSrcLoc(name), true);
	}
#endif
}

CNVRHITracyGpuScope::~CNVRHITracyGpuScope()
{
	SAFE_DELETE(m_vkScope);
	SAFE_DELETE(m_d3d12Scope);
}

#endif // NVRHI_TRACY_PROFILER
