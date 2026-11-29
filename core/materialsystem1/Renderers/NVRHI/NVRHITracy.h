//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2024
//////////////////////////////////////////////////////////////////////////////////
// Description: Tracy GPU profiling for the NVRHI renderer backends
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include <nvrhi/nvrhi.h>

#ifdef NVRHI_TRACY_PROFILER

#include "core/core_common.h"
#include "core/ConVar.h"

namespace tracy { class VkCtx; class VkCtxScope; class D3D12QueueCtx; class D3D12ZoneScope; }

// GPU profiler contexts of the renderer APIs, created on device init by their render
// libraries, null for the APIs without GPU profiling support. The context of the active
// renderer API selects the scope implementation. Vulkan and D3D12 are implemented, their
// contexts are created in NVRHILibraryVK.cpp and NVRHILibraryD3D12.cpp (Windows-only) from
// the device and the graphics queue of the render library.
extern tracy::VkCtx* g_nvrhiTracyGpuCtx;
extern tracy::D3D12QueueCtx* g_nvrhiTracyD3D12Ctx;

class CNVRHITracyGpuScope
{
public:
	CNVRHITracyGpuScope(nvrhi::ICommandList* cmdList, const char* name);
	~CNVRHITracyGpuScope();

	CNVRHITracyGpuScope(const CNVRHITracyGpuScope&) = delete;
	void operator=(const CNVRHITracyGpuScope&) = delete;

private:
	tracy::VkCtxScope*		m_vkScope{ nullptr };
	tracy::D3D12ZoneScope*	m_d3d12Scope{ nullptr };
};

// sends the recorded GPU timestamps to the profiler, called on command buffer submission;
// only the timestamps available on the GPU are read
void NVRHITracyCollect();

// deletes the profiling scopes of a recorder: the top-level scope, if any, and the debug
// group scopes. The command list must be open - the scope destructors write the end
// timestamps into it, and the NVRHI rendering pass state of the list is ended first. A null
// command list (the recorder was already ended) leaks the scopes on purpose: no timestamps
// can be written into a closed command buffer, and the zones stay dangling in the profiler,
// which is harmless for the server.
inline void NVRHITracyFlushScopes(nvrhi::ICommandList* cmdList, CNVRHITracyGpuScope*& topScope, FixedArray<CNVRHITracyGpuScope*, 16>& groupScopes)
{
	if (cmdList == nullptr)
	{
		topScope = nullptr;
		groupScopes.clear();
		return;
	}

	cmdList->clearState();
	delete topScope;
	topScope = nullptr;
	for (CNVRHITracyGpuScope* scope : groupScopes)
		delete scope;
	groupScopes.clear();
}

#else // NVRHI_TRACY_PROFILER

// profiler is not compiled in, stubs keep the call sites free of #ifdef
class CNVRHITracyGpuScope
{
public:
	CNVRHITracyGpuScope(nvrhi::ICommandList* cmdList, const char* name) { (void)cmdList; (void)name; }
};

inline void NVRHITracyFlushScopes(nvrhi::ICommandList* cmdList, CNVRHITracyGpuScope*& topScope, FixedArray<CNVRHITracyGpuScope*, 16>& groupScopes)
{
	(void)cmdList;
	(void)topScope;
	(void)groupScopes;
}

#endif // NVRHI_TRACY_PROFILER
