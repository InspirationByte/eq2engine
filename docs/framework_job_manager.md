# Job manager — `framework/core/platform/eqjobmanager.h`

The job system runs short tasks on a pool of worker threads, with dependencies between jobs. It is
not included by `core/core_common.h`:

Always include the public interface header, not `eqjobmanager.h` directly:

```cpp
#include "core/IEqParallelJobs.h"
```

Implementation: `framework/core/platform/eqjobmanager.cpp`.

The engine-wide instance is available through `g_parallelJobs` (`public/core/IEqParallelJobs.h`,
implemented in `e2Core`). It also keeps the named job managers, see [Job managers](#job-managers).

## Quick use — `g_parallelJobs`

```cpp
// function job: fn(data, index) is called `count` times on one worker
g_parallelJobs->AddJob([](void* data, int i) {
	ProcessChunk(static_cast<Chunk*>(data), i);
}, chunks, numChunks);

// own job object
g_parallelJobs->AddJob(&m_buildJob);

g_parallelJobs->Wait();			// wait until the jobs of all managers completed
```

`IEqParallelJobManager`: `AddJob(job)`, `AddJob(fn, data, count)` (the created job is deleted
when finished), `Wait(timeout)`, `AllJobsCompleted()` (both for all managers), `GetJobThreadsCount()`, `GetJobMng()`
(default `CEqJobManager`), `GetJobMng(name)`, `CreateJobMng(name, queueSize, priority)`.

## Job managers

`e2Core` owns the job managers, each has own queue and threads. A job waits only behind the jobs of its manager:

| Name | Priority | Jobs |
|---|---|---|
| default, `GetJobMng()` | `TP_NORMAL` | Short jobs that a frame waits for: simulation, physics, sounds |
| `JOBMNG_BACKGROUND` (`engBackground`) | `TP_BELOW_NORMAL` | Loading of models, materials, regions, creation of pipelines and other jobs that take many milliseconds |

```cpp
g_parallelJobs->GetJobMng(JOBMNG_BACKGROUND)->InitStartJob(loadJob);

// in the initialization of a system, by the main thread. The second call returns the same one
m_jobMng = g_parallelJobs->CreateJobMng("RenderJobMng", 512, Threading::TP_ABOVE_NORMAL);
```

- `Init` creates the two of the table. The default one has a thread per CPU core (at least 4, or `job_threads`), the
  background one has two less: with all cores taken by long jobs the main thread waits for a core, and the thread
  priority does not help on every system (Proton). `CreateJobMng` adds one more with as many threads as the default one has, up to
  8 managers in total; all are deleted by `Shutdown`.
- `GetJobMng(name)` takes no lock and can be called by jobs; it returns `nullptr` for an unknown name.
- Do not call `g_parallelJobs->Wait()` in a job: it waits for the workers of every manager, including the current one.

## Jobs — `IParallelJob`

Derive from `IParallelJob` and implement `Execute()`.

```cpp
class CBuildNavJob : public IParallelJob
{
public:
	CBuildNavJob() : IParallelJob("BuildNav") {}
	void Execute() override { ... }
};
```

Lifecycle (`EPhase`): `JOB_INIT` → `JOB_STARTED` (submitted, may be waiting for dependencies) →
`JOB_DONE`.

- `InitJob()` — resets a finished job so it can be started again; clears its dependency links.
  A job object may be reused only after it is done.
- `AddWait(otherJob)` — this job starts only after `otherJob` is done. Call it before starting
  this job; a dependency that is already done is ignored.
- `InitSignal(manualReset = true)` — creates a done-signal (`GetSignal()`), raised when the job is
  done and cleared by `InitJob()`. Use it to wait for one specific job:
  `job.GetSignal()->Wait()`.
- `DeleteOnFinish(true)` — the manager deletes the job object after execution (for jobs created
  with `PPNew`).
- `GetName()` — the name is used as the profiler zone name (`PROF_EVENT`) during execution.

Built-in job types:

| Type | Purpose |
|---|---|
| `FunctionJob(name, fn, data, count)` | Calls `fn(data, i)` for `i` in `[0, count)` sequentially in one job |
| `SyncJob(name)` | Empty job — a synchronization point for several dependencies |
| `BatchedJob<ITEM>` | Splits a list of items across all worker threads (see below) |

## Dependencies

```cpp
// A and B run in parallel, C runs after both
jobC.AddWait(&jobA);
jobC.AddWait(&jobB);

jobMng.StartJob(&jobC, false);	// C is registered but blocked
jobMng.StartJob(&jobA, false);
jobMng.StartJob(&jobB, false);
jobMng.Submit(3);				// wake workers

jobC.GetSignal()->Wait();		// requires jobC.InitSignal()
```

Jobs whose dependencies are done are queued immediately; blocked jobs are queued by the worker that
finishes their last dependency.

## CEqJobManager

```cpp
CEqJobManager jobMng("MyPool", numThreads, queueSize);	// + stackSize, thread priority
```

- `StartJob(job, submit = true)` — starts a job in `JOB_INIT` phase. With `submit = false` the job
  is only queued; call `Submit(numWorkers)` once after starting a group of jobs to wake workers.
- `InitStartJob(job)` — `InitJob()` + `StartJob()` (for reused job objects).
- `Wait(timeout)` — waits until every worker thread has run out of work (the timeout applies to
  each worker in turn).
- `AllJobsCompleted()`, `GetJobThreadsCount()`.
- Jobs of one manager may wait for jobs of another one (`AddWait`); each job runs on the manager that started it.
- `queueSize` limits the number of jobs queued at the same time; overflowing it asserts.

## BatchedJob

`BatchedJob<ITEM>` processes a list of items on all job threads: worker `k` processes items
`k, k + N, k + 2N, ...` (N — thread count). The batched job itself completes after all workers.

```cpp
class CCullObjectsJob : public BatchedJob<CRenderObject*>
{
public:
	CCullObjectsJob() : BatchedJob("CullObjects") {}

private:
	BatchItems GetJobItems() override { return m_objects; }
	void Process(CRenderObject* obj) override { obj->Cull(m_frustum); }

	Array<CRenderObject*>	m_objects{ PP_SL };
	maVolume					m_frustum;
};

m_cullJob.InitJob();
m_cullJob.StartJobs(*g_parallelJobs->GetJobMng());
m_cullJob.GetSignal()->Wait();
```

- `GetJobItems()` returns the items as `ArrayRef<ITEM>`; `Process(item)` is called for each item
  on worker threads, so it must be thread-safe.
- `OnInitWorker(worker)` — optional hook called for each worker before it starts.
- The signal is created by the `BatchedJob` constructor.

## Guidelines

- Jobs must not block waiting for other jobs; express ordering with `AddWait` or `SyncJob`.
- Keep per-thread results in `Threading::CEqTLS<T>` (`framework_multithreading.md`) and merge them
  after the jobs are done.
- Do not destroy or re-init a job object while it is in `JOB_STARTED` phase.
