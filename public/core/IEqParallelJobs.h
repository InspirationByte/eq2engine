//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2023
//////////////////////////////////////////////////////////////////////////////////
// Description: Multithreaded job manager
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "core/platform/eqjobmanager.h"

// Loading and other long jobs that no frame waits for: they do not hold the workers of the frame jobs
static constexpr const char* JOBMNG_BACKGROUND = "engBackground";

//--------------------------------------------
// job manager

class IEqParallelJobManager : public IEqCoreModule
{
public:
	CORE_INTERFACE("E2_ParallelJobManager_005")

	// creates new job thread
	virtual bool			Init() = 0;
	virtual void			Shutdown() = 0;

	// adds the job to the queue
	virtual void			AddJob(IParallelJob* job) = 0;

	// adds the job to the queue
	virtual void			AddJob(EQ_JOB_FUNC jobFn, void* args = nullptr, int count = 1) = 0;	// and puts JOB_FLAG_DELETE flag for this job

	// waits for all job managers
	virtual void			Wait(int waitTimeout = Threading::WAIT_INFINITE) = 0;

	virtual bool			AllJobsCompleted() const = 0;
	virtual int				GetJobThreadsCount() const = 0;

	// default job manager, for the short jobs of a frame
	virtual CEqJobManager*	GetJobMng() const = 0;

	// registered job manager, nullptr when there is no such name. Can be called by any thread
	virtual CEqJobManager*	GetJobMng(const char* name) const = 0;

	// registers a job manager with own threads, as many as the default one has. It lives until Shutdown.
	// Returns the existing one when the name is registered. Called by the main thread only
	virtual CEqJobManager*	CreateJobMng(const char* name, int queueSize, Threading::ThreadPriority_e priority = Threading::TP_NORMAL) = 0;
};

INTERFACE_SINGLETON(IEqParallelJobManager, g_parallelJobs)
