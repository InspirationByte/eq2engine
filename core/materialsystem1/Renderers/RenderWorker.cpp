//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2023
//////////////////////////////////////////////////////////////////////////////////
// Description: Render worker thread
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IEqParallelJobs.h"
#include "RenderWorker.h"

using namespace Threading;

static CEqMutex s_renderWorkerMutex;
CRenderWorker g_renderWorker;

//------------------------------

void CRenderWorker::Init(RenderWorkerHandler* workHandler, REND_FUNC_TYPE loopFunc, int workPoolSize)
{
	m_workHandler = workHandler;
	m_loopFunc = std::move(loopFunc);

	StartWorkerThread("RenderWorkerThread", TP_ABOVE_NORMAL);
}

void CRenderWorker::Shutdown()
{
	StopThread();
}

int CRenderWorker::WaitForExecute(const char* name, REND_FUNC_TYPE f)
{
	const uintptr_t thisThreadId = Threading::GetCurrentThreadID();

	if (m_workHandler->IsMainThread(thisThreadId)) // not required for main thread
	{
		const int res = f();
		if (m_loopFunc)
			m_loopFunc();
		return res;
	}

	// waits only for the work queued before it: other threads keep queueing uploads while regions are loaded
	static constexpr int WORK_WAIT_FOR_COMPLETE = -10000;
	volatile int result = WORK_WAIT_FOR_COMPLETE;
	Execute(name, [&f, &result]() {
		const int res = f();
		ASSERT(res != WORK_WAIT_FOR_COMPLETE);
		Atomic::Exchange(result, res);
		return res;
	});

	while (Atomic::Load(result) == WORK_WAIT_FOR_COMPLETE)
		Platform_Sleep(0);

	return result;
}

void CRenderWorker::Execute(const char* name, REND_FUNC_TYPE f)
{
	{
		CScopedMutex m(s_renderWorkerMutex);
		m_asyncJobList.append(Work{ name, std::move(f) });
	}

	SignalWork();
}

int CRenderWorker::Run()
{
	Work work;
	{
		CScopedMutex m(s_renderWorkerMutex);
		if (m_asyncJobList.getCount())
		{
			work = std::move(*m_asyncJobList.first());
			m_asyncJobList.remove(m_asyncJobList.first());
		}
	}

	if (work.func)
	{
		PROF_EVENT(work.name);
		work.func();
	}

	if (m_loopFunc)
		m_loopFunc();

	// more work available
	if (m_asyncJobList.getCount())
		SignalWork();

	return 0;
}
