//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: multithreaded job manager
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IDkCore.h"
#include "core/IEqCPUServices.h"
#include "core/ConVar.h"
#include "core/IConsoleCommands.h"
#include "eqParallelJobs.h"


using namespace Threading;

EXPORTED_INTERFACE(IEqParallelJobManager, CEqParallelJobManager);

DECLARE_CVAR(job_threads, "-1", nullptr, CV_CHEAT | CV_UNREGISTERED);
DECLARE_CVAR(job_debugProcessAffinity, "-1", nullptr, CV_CHEAT | CV_UNREGISTERED);

CEqParallelJobManager::CEqParallelJobManager()
{
	// required by mobile port
	g_eqCore->RegisterInterface(this);
}

CEqParallelJobManager::~CEqParallelJobManager()
{
	g_eqCore->UnregisterInterface<CEqParallelJobManager>();
}

// creates new job thread
bool CEqParallelJobManager::Init()
{
#ifndef _RETAIL
	g_consoleCommands->RegisterCommand(&job_threads);
	g_consoleCommands->RegisterCommand(&job_debugProcessAffinity);
#endif

#ifdef _WIN32
	if (job_debugProcessAffinity.GetInt() != -1)
	{
		SetCurrentProcessAffinity(1i64 << job_debugProcessAffinity.GetInt());
	}
#endif

	constexpr int jobQueueSize = 8192;

	const int numThreadsToSpawn = job_threads.GetInt() == -1 ? maMax(4, g_cpuCaps->GetCPUCount()) : job_threads.GetInt();
	AddJobMng("e2CoreJobMng", numThreadsToSpawn, jobQueueSize, TP_NORMAL);

	// Leave cores to the main and render threads, the thread priority has no effect on some systems (Proton)
	const int numBackgroundThreads = maMax(1, numThreadsToSpawn - 2);
	AddJobMng(JOBMNG_BACKGROUND, numBackgroundThreads, jobQueueSize, TP_BELOW_NORMAL);

	MsgInfo("* Job threads: %d, background: %d\n", GetJobThreadsCount(), numBackgroundThreads);

	return true;
}

void CEqParallelJobManager::Shutdown()
{
#ifndef _RETAIL
	g_consoleCommands->UnregisterCommand(&job_threads);
	g_consoleCommands->UnregisterCommand(&job_debugProcessAffinity);
#endif
	// The default one is the last, others may have jobs that continue on it.
	// The running jobs may start new ones, so a manager can be found until it is deleted
	while (m_numJobMngs > 0)
	{
		SAFE_DELETE(m_jobMngs[m_numJobMngs - 1]);
		Atomic::Decrement(m_numJobMngs);
	}
}

CEqJobManager* CEqParallelJobManager::AddJobMng(const char* name, int numThreads, int queueSize, ThreadPriority_e priority)
{
	ASSERT_MSG(m_numJobMngs < MAX_JOB_MANAGERS, "Too many job managers, can't add %s", name);

	CEqJobManager* jobMng = PPNew CEqJobManager(name, numThreads, queueSize, DEFAULT_THREAD_STACK_SIZE, priority);
	m_jobMngs[m_numJobMngs] = jobMng;
	Atomic::Increment(m_numJobMngs);

	return jobMng;
}

CEqJobManager* CEqParallelJobManager::GetJobMng(const char* name) const
{
	const int numJobMngs = Atomic::Load(m_numJobMngs);
	for (int i = 0; i < numJobMngs; ++i)
	{
		if (!CString::Compare(m_jobMngs[i]->GetName(), name))
			return m_jobMngs[i];
	}

	return nullptr;
}

CEqJobManager* CEqParallelJobManager::CreateJobMng(const char* name, int queueSize, ThreadPriority_e priority)
{
	CEqJobManager* jobMng = GetJobMng(name);
	if (jobMng)
		return jobMng;

	return AddJobMng(name, GetJobThreadsCount(), queueSize, priority);
}

// adds the job to the queue
void CEqParallelJobManager::AddJob(IParallelJob* job)
{
	job->InitJob();
	GetJobMng()->StartJob(job);
}

// adds the job
void CEqParallelJobManager::AddJob(EQ_JOB_FUNC func, void* args, int count /*= 1*/)
{
	ASSERT(count > 0);

	FunctionJob* job = PPNew FunctionJob("PJob", func, args, count);
	job->DeleteOnFinish();
	GetJobMng()->InitStartJob(job);
}

bool CEqParallelJobManager::AllJobsCompleted() const
{
	for (int i = 0; i < m_numJobMngs; ++i)
	{
		if (!m_jobMngs[i]->AllJobsCompleted())
			return false;
	}
	return true;
}

// wait for completion
void CEqParallelJobManager::Wait(int waitTimeout)
{
	for (int i = 0; i < m_numJobMngs; ++i)
		m_jobMngs[i]->Wait(waitTimeout);
}
