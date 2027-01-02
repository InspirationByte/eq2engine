//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Multithreaded job manager
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "core/IEqParallelJobs.h"

//
// Job thread list
//
class CEqParallelJobManager : public IEqParallelJobManager
{
public:
	CEqParallelJobManager();
	virtual ~CEqParallelJobManager();

	bool			IsInitialized() const { return GetJobMng()->GetJobThreadsCount(); }

	// creates new job thread
	bool			Init();
	void			Shutdown();

	// adds the job
	void			AddJob(IParallelJob* job);
	void			AddJob(EQ_JOB_FUNC func, void* args = nullptr, int count = 1);	// and puts JOB_FLAG_DELETE flag for this job

	void			Wait(int waitTimeout = Threading::WAIT_INFINITE);

	bool			AllJobsCompleted() const;
	int				GetJobThreadsCount() const { return GetJobMng()->GetJobThreadsCount(); }

	CEqJobManager*	GetJobMng() const { return m_jobMngs[0]; }
	CEqJobManager*	GetJobMng(const char* name) const;
	CEqJobManager*	CreateJobMng(const char* name, int queueSize, Threading::ThreadPriority_e priority = Threading::TP_NORMAL);

protected:
	static constexpr int MAX_JOB_MANAGERS = 8;

	CEqJobManager*	AddJobMng(const char* name, int numThreads, int queueSize, Threading::ThreadPriority_e priority);

	// only grows until Shutdown, the count is published after the manager: GetJobMng needs no lock
	CEqJobManager*	m_jobMngs[MAX_JOB_MANAGERS]{ nullptr };		// the first is the default one
	volatile int	m_numJobMngs{ 0 };
};