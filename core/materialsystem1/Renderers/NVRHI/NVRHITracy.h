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

namespace tracy { class VkCtx; class VkCtxScope; }

extern tracy::VkCtx* g_nvrhiTracyGpuCtx;

class CNVRHITracyGpuScope
{
public:
	CNVRHITracyGpuScope(nvrhi::ICommandList* cmdList, const char* name);
	~CNVRHITracyGpuScope();

	CNVRHITracyGpuScope(const CNVRHITracyGpuScope&) = delete;
	void operator=(const CNVRHITracyGpuScope&) = delete;

private:
	tracy::VkCtxScope*	m_vkScope{ nullptr };
};

void NVRHITracyCollect();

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
