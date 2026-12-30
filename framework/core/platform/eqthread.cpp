//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Engine threads
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#ifdef far
#	undef far
#endif
#ifdef near
#	undef near
#endif
#endif // _WIN32

#ifndef _Requires_lock_held_
// GCC stub
#define _Requires_lock_held_(lock)
#endif

#ifdef TRACY_ENABLE
#include <client/TracyLock.hpp>
#include <tracy/Tracy.hpp>
#endif

namespace Threading
{
using threadfunc_t = unsigned int (*)(void*);

#ifdef _WIN32

static_assert(sizeof(CRITICAL_SECTION) <= sizeof(EQWIN32_CRITICAL_SECTION), "Fix EQWIN32_CRITICAL_SECTION size!");
static_assert(sizeof(SRWLOCK) <= sizeof(EQWIN32_SRWLOCK), "Fix EQWIN32_SRWLOCK size!");

#define MS_VC_EXCEPTION 0x406D1388

#pragma pack(push, 8)
typedef struct tagTHREADNAME_INFO {
	DWORD dwType;		// Must be 0x1000.
	LPCSTR szName;		// Pointer to name (in user addr space).
	DWORD dwThreadID;	// Thread ID (-1=caller thread).
	DWORD dwFlags;		// Reserved for future use, must be zero.
} THREADNAME_INFO;
#pragma pack(pop)

using SetThreadDescriptionPROC = HRESULT(__cdecl* )(HANDLE, PCWSTR);
using GetThreadDescriptionPROC = HRESULT(__cdecl* )(HANDLE, PWSTR*);

static bool	s_loadedThreadProc = false;
static SetThreadDescriptionPROC s_SetThreadDescription = nullptr;
static GetThreadDescriptionPROC s_GetThreadDescription = nullptr;

void InitThreadNameAPI()
{
	if (s_loadedThreadProc)
		return;

	HINSTANCE hinstLib;
	hinstLib = LoadLibrary(TEXT("Kernel32.dll"));
	if (hinstLib != NULL)
	{
		s_SetThreadDescription = (SetThreadDescriptionPROC)GetProcAddress(hinstLib, "SetThreadDescription");
		s_GetThreadDescription = (GetThreadDescriptionPROC)GetProcAddress(hinstLib, "GetThreadDescription");
	}
	s_loadedThreadProc = true;
}

void GetThreadName(uintptr_t threadID, char* name, int maxLength)
{
	ASSERT(name);
	name[0] = 0;

	EqWString threadName;
#ifdef _WIN64
	InitThreadNameAPI();
	if (s_GetThreadDescription)
	{
		HANDLE threadHandle = OpenThread(THREAD_QUERY_INFORMATION, false, threadID);
		if (threadHandle != nullptr)
		{
			PWSTR wName;
			if (!FAILED(s_GetThreadDescription(threadHandle, &wName)))
			{
				threadName = wName;
				LocalFree(wName);
			}
			CloseHandle(threadHandle);
		}
	}
#endif
	if (!threadName.Length())
		threadName = EqWString::Format(L"Thread %d", threadID);

	EqString ansiName;
	AnsiUnicodeConverter(ansiName, threadName);

	strcpy_s(name, maxLength, ansiName);
}

void SetThreadNameOLD(uintptr_t threadID, const char* name)
{
	THREADNAME_INFO info;

	info.dwType = 0x1000;
	info.szName = name;
	info.dwThreadID = threadID;
	info.dwFlags = 0;

	__try {
		RaiseException(MS_VC_EXCEPTION, 0, sizeof(info) / sizeof(DWORD), (const ULONG_PTR*)&info);
	}
	// this much is just to keep /analyze quiet
	__except (GetExceptionCode() == MS_VC_EXCEPTION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
		info.dwFlags = 0;
	}
}

void SetThreadName(uintptr_t threadID, const char* name)
{
#ifdef _WIN64
	// Load up SetThreadDescription and see if it is available
	InitThreadNameAPI();

	if (s_SetThreadDescription)
	{
		EqWString wThreadName;
		AnsiUnicodeConverter(wThreadName, name);

		HANDLE threadHandle = OpenThread(THREAD_SET_INFORMATION, false, threadID);
		if (threadHandle != nullptr)
		{
			s_SetThreadDescription(threadHandle, wThreadName);
			CloseHandle(threadHandle);
		}
		return;
	}
#endif
	SetThreadNameOLD(threadID, name);
}

static int GetSystemThreadPriority(ThreadPriority_e priority)
{
	switch (priority)
	{
	case TP_LOWEST:			return THREAD_PRIORITY_LOWEST;
	case TP_BELOW_NORMAL:	return THREAD_PRIORITY_BELOW_NORMAL;
	case TP_ABOVE_NORMAL:	return THREAD_PRIORITY_ABOVE_NORMAL;
	case TP_HIGHEST:		return THREAD_PRIORITY_HIGHEST;
	default:				return THREAD_PRIORITY_NORMAL;
	}
}

uintptr_t ThreadCreate( threadfunc_t fnThread, void* pThreadParams, ThreadPriority_e nPriority,
								  const char* pszThreadName, int nStackSize, bool bSuspended )
{
	const DWORD flags = STACK_SIZE_PARAM_IS_A_RESERVATION | ( bSuspended ? CREATE_SUSPENDED : 0 );

	DWORD threadId;
	HANDLE handle = CreateThread(nullptr,	// LPSECURITY_ATTRIBUTES lpsa, //-V513
									nStackSize,
									(LPTHREAD_START_ROUTINE)fnThread,
									pThreadParams,
									flags,
									&threadId);
	if ( handle == 0 )
	{
		ASSERT_FAIL( "CreateThread failed: %i", GetLastError() );
		return (uintptr_t)0;
	}

	if( nPriority != TP_NORMAL )
		SetThreadPriority( (HANDLE)handle, GetSystemThreadPriority(nPriority) );

	SetThreadName(threadId, pszThreadName);

	// Under Windows, we don't set the thread affinity and let the OS deal with scheduling

	return (uintptr_t)handle;
}

uintptr_t GetCurrentThreadID()
{
	return GetCurrentThreadId();
}

void SetCurrentThreadName(const char* name)
{
	SetThreadName(GetCurrentThreadID(), name);
}

void SetCurrentThreadPriority(ThreadPriority_e priority)
{
	SetThreadPriority(GetCurrentThread(), GetSystemThreadPriority(priority));
}

void SetCurrentThreadAffinity(uintptr_t affinityMask)
{
	SetThreadAffinityMask(GetCurrentThread(), affinityMask);
}

void GetCurrentProcessAffinity(uintptr_t& processAffinityMask, uintptr_t& systemAffinityMask)
{
	GetProcessAffinityMask(GetCurrentProcess(), &processAffinityMask, &systemAffinityMask);
}

void SetCurrentProcessAffinity(uintptr_t processAffinityMask)
{
	SetProcessAffinityMask(GetCurrentProcess(), processAffinityMask);
}

uintptr_t ThreadGetID(uintptr_t handle)
{
	return (uintptr_t)GetThreadId((HANDLE)handle);
}

void ThreadDestroy( uintptr_t threadHandle )
{
	if ( threadHandle == 0 )
	{
		return;
	}

	WaitForSingleObject( (HANDLE)threadHandle, INFINITE );
	CloseHandle( (HANDLE)threadHandle );
}

void YieldCurrentThread()
{
	// FIXME: Sleep(1)
	SwitchToThread();
}

bool TLSAlloc(TlsHandle_t& handle)
{
    handle = (TlsHandle_t)TlsAlloc();
    if (handle == TLS_OUT_OF_INDEXES)
    {
        handle = INVALID_TLS_HANDLE;
        return false;
    }
	return true;
}

void TLSFree(TlsHandle_t handle)
{
    if(handle == INVALID_TLS_HANDLE)
		return;
    TlsFree(handle);
}

void TLSSet(TlsHandle_t handle, void* value)
{
    ASSERT_MSG(handle != INVALID_TLS_HANDLE, "TLS handle is not valid");
    TlsSetValue(handle, value);
}

void* TLSGet(TlsHandle_t handle)
{
    ASSERT_MSG(handle != INVALID_TLS_HANDLE, "TLS handle is not valid");
    return TlsGetValue(handle);
}

//----------------------------------------------------------
// Signal

void SignalCreate( SignalHandle_t& handle, bool bManualReset )
{
	handle = CreateEvent(nullptr, bManualReset, FALSE, nullptr);
}

void SignalDestroy( SignalHandle_t& handle )
{
	CloseHandle( handle );
}

void SignalRaise( SignalHandle_t& handle )
{
	SetEvent( handle );
}

void SignalClear( SignalHandle_t& handle )
{
	// events are created as auto-reset so this should never be needed
	ResetEvent( handle );
}

bool SignalWait( SignalHandle_t& handle, int nTimeout )
{
	if(handle == 0)
		return true;

	DWORD result = WaitForSingleObject( handle, nTimeout );
	ASSERT( result == WAIT_OBJECT_0 || ( nTimeout != INFINITE && result == WAIT_TIMEOUT ) );
	return ( result == WAIT_OBJECT_0 );
}

//----------------------------------------------------------
// Mutual Exclusion

void MutexCreate( MutexHandle_t& handle )
{
	InitializeCriticalSection( (LPCRITICAL_SECTION)&handle);
}

void MutexDestroy( MutexHandle_t& handle )
{
	DeleteCriticalSection((LPCRITICAL_SECTION)&handle );
}

bool MutexLock( MutexHandle_t& handle, bool bBlocking )
{
	if ( TryEnterCriticalSection((LPCRITICAL_SECTION)&handle ) == 0 )
	{
		if ( !bBlocking )
			return false;

		EnterCriticalSection((LPCRITICAL_SECTION)&handle );
	}

	return true;
}

void MutexUnlock( MutexHandle_t& handle )
{
	LeaveCriticalSection((LPCRITICAL_SECTION)&handle );
}

//----------------------------------------------------------
// Read-Write locks

void ReadWriteLockCreate(ReadWriteLockHandle_t& handle)
{
	InitializeSRWLock((PSRWLOCK)&handle);
}

void ReadWriteLockDestroy(ReadWriteLockHandle_t& handle)
{
}

void ReadWriteLockRead(ReadWriteLockHandle_t& handle)
{
	AcquireSRWLockShared((PSRWLOCK)&handle);
}

bool ReadWriteLockWrite(ReadWriteLockHandle_t& handle, bool bBlocking)
{
	if (bBlocking)
	{
		AcquireSRWLockExclusive((PSRWLOCK)&handle);
	}
	else
	{
		if (!TryAcquireSRWLockExclusive((PSRWLOCK)&handle))
			return false;
	}

	return true;
}

void ReadWriteUnlockRead(ReadWriteLockHandle_t& handle)
{
	ReleaseSRWLockShared((PSRWLOCK)&handle);
}

void ReadWriteUnlockWrite(_Requires_lock_held_(handle) ReadWriteLockHandle_t& handle)
{
	ReleaseSRWLockExclusive((PSRWLOCK)&handle);
}

#elif defined(PLAT_POSIX)
#include <fcntl.h>
#include <unistd.h>

// Any other (POSIX)

void GetThreadName(uintptr_t threadID, char* name, int maxLength)
{
	ASSERT(name);

	name[0] = 0;

    char threadName[64];
    snprintf(threadName, sizeof(threadName), "/proc/self/task/%d/comm", threadID);
    
	const int fd = open(threadName, O_RDONLY);
	if(fd == -1)
		return;
	
	size_t n = read(fd, name, maxLength-1);
	if(n > 0) name[n-1] = 0;

	close(fd);
}

void SetThreadName(uintptr_t threadID, const char* name)
{
	pthread_setname_np(threadID, name);
}

using pthread_function_t = void* ( * )( void* );

uintptr_t ThreadCreate( threadfunc_t fnThread, void* pThreadParams, ThreadPriority_e nPriority,
								  const char* pszThreadName, int nStackSize, bool bSuspended )
{
	pthread_attr_t attr;
	pthread_attr_init( &attr );

	if( pthread_attr_setdetachstate( &attr, PTHREAD_CREATE_JOINABLE ) != 0 )
	{
		ASSERT_FAIL( "pthread_attr_setdetachstate %s failed\n", pszThreadName );
		return ( uintptr_t )0;
	}

	pthread_t handle;
	if( pthread_create( &handle, &attr, reinterpret_cast<pthread_function_t>(fnThread), pThreadParams ) != 0 )
	{
		ASSERT_FAIL( "pthread_create %s failed\n", pszThreadName );
		return ( uintptr_t )0;
	}
	
	pthread_setname_np(handle, pszThreadName);

	pthread_attr_destroy( &attr );

	return ( uintptr_t )handle;
}

uintptr_t GetCurrentThreadID()
{
	return ( uintptr_t )pthread_self();
}

void SetCurrentThreadName(const char* name)
{
	SetThreadName(GetCurrentThreadID(), name);
}

void SetCurrentThreadPriority(ThreadPriority_e priority)
{
	// threads are created with the default priority too
}

void SetCurrentThreadAffinity(uintptr_t affinityMask)
{
	cpu_set_t cpuSet;
	CPU_ZERO(&cpuSet);
    for (int i = 0; i < sizeof(uintptr_t) * 8; i++) 
	{
        if (affinityMask & (1ull << i))
		{
            CPU_SET(i, &cpuSet);
        }
    }
	pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuSet);
}

static uintptr_t CpuSetToMask(const cpu_set_t& cpuset)
{
    uintptr_t mask = 0;
    for (int i = 0; i < sizeof(uintptr_t) * 8; i++)
	{
        if (CPU_ISSET(i, &cpuset))
            mask |= (1ull << i);
    }
    return mask;
}

void GetCurrentProcessAffinity(uintptr_t& processAffinityMask, uintptr_t& systemAffinityMask)
{
	cpu_set_t cpuset;
    CPU_ZERO(&cpuset);

    if (sched_getaffinity(0, sizeof(cpu_set_t), &cpuset) == 0)
        processAffinityMask = CpuSetToMask(cpuset);
    else
        processAffinityMask = 0;

    const long numCores = sysconf(_SC_NPROCESSORS_ONLN);
    systemAffinityMask = 0;
    for (int i = 0; i < numCores && i < sizeof(uintptr_t) * 8; i++)
        systemAffinityMask |= (1ull << i);
}

void SetCurrentProcessAffinity(uintptr_t processAffinityMask)
{
    cpu_set_t cpuSet;
    CPU_ZERO(&cpuSet);
    for (int i = 0; i < sizeof(uintptr_t) * 8; i++)
	{
        if (processAffinityMask & (1ull << i))
		{
            CPU_SET(i, &cpuSet);
        }
    }

    sched_setaffinity(0, sizeof(cpu_set_t), &cpuSet);
}

uintptr_t ThreadGetID(uintptr_t threadHandle)
{
    return threadHandle;
}

void ThreadDestroy( uintptr_t threadHandle )
{
	if( threadHandle == 0 )
		return;

	char name[128]{ 0 };

#if 0 //!defined(__ANDROID__)
	if( pthread_cancel( ( pthread_t )threadHandle ) != 0 )
	{
		ASSERT_FAIL( "pthread_cancel %s failed\n", name );
	}
#endif

	if( pthread_join( ( pthread_t )threadHandle, nullptr) != 0 )
	{
		ASSERT_FAIL( "pthread_join %s failed\n", name );
	}
}

void YieldCurrentThread()
{
	sched_yield();
}

bool TLSAlloc(TlsHandle_t& handle)
{
    if (pthread_key_create(&handle, nullptr) != 0)
    {
        handle = INVALID_TLS_HANDLE;
        return false;
    }
	return true;
}

void TLSFree(TlsHandle_t handle)
{
    if(handle == INVALID_TLS_HANDLE)
		return;
    pthread_key_delete(handle);
}

void TLSSet(TlsHandle_t handle, void* value)
{
    ASSERT_MSG(handle != INVALID_TLS_HANDLE, "TLS handle is not valid");
    pthread_setspecific(handle, value);
}

void* TLSGet(TlsHandle_t handle)
{
    ASSERT_MSG(handle != INVALID_TLS_HANDLE, "TLS handle is not valid");
    return pthread_getspecific(handle);
}


//----------------------------------------------------------
// Signal

void SignalCreate( SignalHandle_t& handle, bool bManualReset )
{
	handle.manualReset = bManualReset;

	// if this is true, the signal is only set to nonsignaled when Clear() is called,
	// else it's "auto-reset" and the state is set to !signaled after a single waiting
	// thread has been released

	// the inital state is always "not signaled"
	handle.signaled = false;
	handle.waiting = 0;
	handle.numRaises = 0;
	handle.numReleases = 0;

	pthread_mutex_init( &handle.mutex, nullptr);

	pthread_cond_init( &handle.cond, nullptr);
}

void SignalDestroy( SignalHandle_t& handle )
{
	handle.signaled = false;
	handle.waiting = 0;
	pthread_mutex_destroy( &handle.mutex );
	pthread_cond_destroy( &handle.cond );
}

void SignalRaise( SignalHandle_t& handle )
{
	pthread_mutex_lock( &handle.mutex );

	if( handle.manualReset )
	{
		// signaled until reset
		handle.signaled = true;
		++handle.numRaises;
		// wake *all* threads waiting on this cond
		pthread_cond_broadcast( &handle.cond );
	}
	else
	{
		// automode: signaled until first thread is released
		if( handle.waiting > handle.numReleases )
		{
			// there are waiting threads => release one
			++handle.numReleases;
			pthread_cond_signal( &handle.cond );
		}
		else
		{
			// no waiting threads, save signal
			handle.signaled = true;
			// while the MSDN documentation is a bit unspecific about what happens
			// when SetEvent() is called n times without a wait inbetween
			// (will only one wait be successful afterwards or n waits?)
			// it seems like the signaled state is a flag, not a counter.
			// http://stackoverflow.com/a/13703585 claims the same.
		}
	}

	pthread_mutex_unlock( &handle.mutex );
}

void SignalClear( SignalHandle_t& handle )
{
	// events are created as auto-reset so this should never be needed
	pthread_mutex_lock( &handle.mutex );

	// TODO: probably signaled could be atomically changed?
	handle.signaled = false;

	pthread_mutex_unlock( &handle.mutex );
}

bool SignalWait( SignalHandle_t& handle, int nTimeout )
{
	int status = 0;
	pthread_mutex_lock( &handle.mutex );

	if( handle.signaled ) // there is a signal that hasn't been used yet
	{
		if( ! handle.manualReset ) // for auto-mode only one thread may be released - this one.
			handle.signaled = false;
	}
	else // we'll have to wait for a signal
	{
		timespec ts;
		if( nTimeout != WAIT_INFINITE )
		{
			clock_gettime( CLOCK_REALTIME, &ts );

			ts.tv_nsec += ( nTimeout % 1000 ) * 1000000; // millisec to nanosec
			ts.tv_sec  += nTimeout / 1000;
			if( ts.tv_nsec >= 1000000000 ) // nanoseconds are more than one second
			{
				ts.tv_nsec -= 1000000000; // remove one second in nanoseconds
				ts.tv_sec += 1; // add one second to seconds
			}
		}

		// pthread_cond_wait may return without a signal, so the state is checked after it.
		// The signal can be already cleared when the thread wakes up, it is released anyway
		const uint startRaises = handle.numRaises;
		auto isReleased = [&]() {
			return handle.manualReset ? handle.numRaises != startRaises : handle.numReleases > 0;
		};

		++handle.waiting;
		while( !isReleased() && status == 0 )
		{
			status = nTimeout == WAIT_INFINITE
				? pthread_cond_wait( &handle.cond, &handle.mutex )
				: pthread_cond_timedwait( &handle.cond, &handle.mutex, &ts );
		}
		--handle.waiting;

		if( isReleased() )
		{
			status = 0;
			if( ! handle.manualReset )
				--handle.numReleases;
		}
	}

	pthread_mutex_unlock( &handle.mutex );

	ASSERT( status == 0 || ( nTimeout != WAIT_INFINITE && status == ETIMEDOUT ) );

	return ( status == 0 );
}

//----------------------------------------------------------
// Mutual Exclusion

void MutexCreate( MutexHandle_t& handle )
{
	pthread_mutexattr_t attr;

	pthread_mutexattr_init( &attr );
	pthread_mutexattr_settype( &attr, PTHREAD_MUTEX_ERRORCHECK );
	pthread_mutex_init( &handle, &attr );

	pthread_mutexattr_destroy( &attr );
}

void MutexDestroy( MutexHandle_t& handle )
{
	pthread_mutex_destroy( &handle );
}

bool MutexLock( MutexHandle_t& handle, bool bBlocking )
{
	if( pthread_mutex_trylock( &handle ) != 0 )
	{
		if( !bBlocking )
		{
			return false;
		}
		pthread_mutex_lock( &handle );
	}

	return true;
}

void MutexUnlock( MutexHandle_t& handle )
{
	pthread_mutex_unlock( & handle );
}

//----------------------------------------------------------
// Read-Write locks

void ReadWriteLockCreate(ReadWriteLockHandle_t& handle)
{
	pthread_rwlockattr_t attr;
	pthread_rwlockattr_init(&attr);
#ifdef __GLIBC__
	// readers come first by default, threads that read in turns can hold a writer back for long.
	// PTHREAD_RWLOCK_PREFER_WRITER_NP does nothing in glibc
	pthread_rwlockattr_setkind_np(&attr, PTHREAD_RWLOCK_PREFER_WRITER_NONRECURSIVE_NP);
#endif
	pthread_rwlock_init(&handle, &attr);
	pthread_rwlockattr_destroy(&attr);
}

void ReadWriteLockDestroy(ReadWriteLockHandle_t& handle)
{
	pthread_rwlock_destroy(&handle);
}

void ReadWriteLockRead(ReadWriteLockHandle_t& handle)
{
	pthread_rwlock_rdlock(&handle);
}

bool ReadWriteLockWrite(ReadWriteLockHandle_t& handle, bool bBlocking)
{
	if (bBlocking)
	{
		pthread_rwlock_wrlock(&handle);
	}
	else
	{
		if (pthread_rwlock_trywrlock(&handle) != 0)
			return false;
	}

	return true;
}

void ReadWriteUnlockRead(ReadWriteLockHandle_t& handle)
{
	pthread_rwlock_unlock(&handle);
}

void ReadWriteUnlockWrite(_Requires_lock_held_(handle) ReadWriteLockHandle_t& handle)
{
	pthread_rwlock_unlock(&handle);
}

#endif // _WIN32

//-------------------------------------------------------------------------------------------------------------------------

CEqThread::CEqThread() 
	: m_SignalWorkerDone(true)
{
}

CEqThread::~CEqThread()
{
	StopThread( true );

	if ( m_nThreadHandle )
		ThreadDestroy( m_nThreadHandle );
}

uintptr_t CEqThread::GetThreadID() const 
{
	return ThreadGetID(m_nThreadHandle);
}

bool CEqThread::StartThread( const char * name, ThreadPriority_e priority, int stackSize )
{
	if ( m_bIsRunning )
		return false;

	m_szName = name;

	m_bIsTerminating = false;

	if ( m_nThreadHandle )
		ThreadDestroy( m_nThreadHandle );

	m_nThreadHandle = ThreadCreate( (threadfunc_t)ThreadProc, this, priority, name, stackSize, false );

	m_bIsRunning = true;
	return true;
}

bool CEqThread::StartWorkerThread( const char * name_, ThreadPriority_e priority, int stackSize )
{
	if ( m_bIsRunning )
		return false;

	m_bIsWorker = true;

	const bool result = StartThread( name_, priority, stackSize );

	m_SignalWorkerDone.Wait();

	return result;
}

void CEqThread::StopThread( bool wait )
{
	if ( !m_bIsRunning || m_bIsTerminating )
		return;

	if ( m_bIsWorker )
	{
		m_SignalMutex.Lock();

		m_bMoreWorkToDo = true;

		m_SignalWorkerDone.Clear();

		m_bIsTerminating = true;

		m_SignalMoreWorkToDo.Raise();

		m_SignalMutex.Unlock();
	}
	else
		m_bIsTerminating = true;

	if ( wait )
	{
		// The thread itself and not m_SignalWorkerDone: at the process exit the system terminates threads
		// before the static objects are destroyed, and nobody raises the signal
		ThreadDestroy( m_nThreadHandle );
		m_nThreadHandle = 0;
		m_bIsRunning = false;
	}
}

bool CEqThread::WaitForThread(int timeout)
{
	if ( m_bIsWorker )
	{
		return m_SignalWorkerDone.Wait(timeout);
	}
	else if ( m_bIsRunning )
	{
		ThreadDestroy( m_nThreadHandle );
		m_nThreadHandle = 0;
		return true;
	}
	return false;
}

void CEqThread::SignalWork()
{
	if ( m_bIsWorker )
	{
		m_SignalMutex.Lock();

		m_bMoreWorkToDo = true;

		m_SignalWorkerDone.Clear();

		m_SignalMoreWorkToDo.Raise();

		m_SignalMutex.Unlock();
	}
}

bool CEqThread::IsWorkDone()
{
	if ( m_bIsWorker )
	{
		// a timeout of 0 will return immediately with true if signaled
		if ( m_SignalWorkerDone.Wait( 0 ) )
			return true;
	}

	return false;
}

int CEqThread::ThreadProc( CEqThread* thread )
{
	int retVal = 0;

	if ( thread->m_bIsWorker )
	{
		for( ; ; )
		{
			thread->m_SignalMutex.Lock();

			if ( thread->m_bMoreWorkToDo )
			{
				thread->m_bMoreWorkToDo = false;

				thread->m_SignalMoreWorkToDo.Clear();
				thread->m_SignalMutex.Unlock();
			}
			else
			{
				thread->m_SignalWorkerDone.Raise();
				thread->m_SignalMutex.Unlock();

				thread->m_SignalMoreWorkToDo.Wait();
				continue;
			}

			if ( thread->m_bIsTerminating )
				break;

			retVal = thread->Run();
		}

		thread->m_SignalWorkerDone.Raise();
	}
	else
		retVal = thread->Run();

	thread->m_bIsRunning = false;

	PROF_RELEASE_THREAD_MARKERS();

	return retVal;
}

int CEqThread::Run()
{
	// The Run() is not pure virtual because on destruction of a derived class
	// the virtual function pointer will be set to NULL before the CEqThread
	// destructor actually stops the thread.

	return 0;
}

//--------------------------------------------------------

#ifdef TRACY_ENABLE

// source locations announced to the profiler by every lock instance of the type
static constexpr tracy::SourceLocationData s_tracyMutexSrcloc{ "CEqMutex", "Threading::CEqMutex", TracyFile, TracyLine, 0 };
static constexpr tracy::SourceLocationData s_tracyRwLockSrcloc{ "CEqReadWriteLock", "Threading::CEqReadWriteLock", TracyFile, TracyLine, 0 };

// true when the profiler is running and accepts events
static bool ProfilerConnectedForEvents()
{
#ifdef TRACY_ON_DEMAND
	return tracy::ProfilerAvailable() && tracy::GetProfiler().IsConnected();
#else
	return tracy::ProfilerAvailable();
#endif
}

#endif // TRACY_ENABLE

CEqMutex::CEqMutex()
{
	MutexCreate(m_nHandle);
}

CEqMutex::~CEqMutex()
{
	MutexDestroy(m_nHandle);

#ifdef TRACY_ENABLE
	delete static_cast<tracy::LockableCtx*>(Atomic::Load(m_tracyCtx));
	Atomic::Store(m_tracyCtx, static_cast<void*>(nullptr));
#endif
}

bool CEqMutex::Lock(bool blocking)
{
#ifdef TRACY_ENABLE
	if (tracy::LockableCtx* tracyCtx = static_cast<tracy::LockableCtx*>(Atomic::Load(m_tracyCtx)))
	{
		if (blocking)
		{
			// the wait start time is recorded before the actual lock, the obtain time after it
			const bool reportObtain = tracyCtx->BeforeLock();
			const bool locked = MutexLock(m_nHandle, blocking);
			if (reportObtain)
				tracyCtx->AfterLock();
			return locked;
		}

		// non-blocking lock never waits, only a successful attempt is reported
		const bool locked = MutexLock(m_nHandle, blocking);
		tracyCtx->AfterTryLock(locked);
		return locked;
	}
#endif

	const bool locked = MutexLock(m_nHandle, blocking);

#ifdef TRACY_ENABLE
	// the lock that triggered the creation is not reported itself; the context is published
	// with a compare-exchange, the losing thread discards its copy
	if (locked && ProfilerConnectedForEvents())
	{
		tracy::LockableCtx* newCtx = new tracy::LockableCtx(&s_tracyMutexSrcloc);
		if (Atomic::CompareExchange<void>(m_tracyCtx, nullptr, static_cast<void*>(newCtx)) != nullptr)
			delete newCtx;
	}
#endif

	return locked;
}

void CEqMutex::Unlock()
{
#ifdef TRACY_ENABLE
	tracy::LockableCtx* tracyCtx = static_cast<tracy::LockableCtx*>(Atomic::Load(m_tracyCtx));
	if (tracyCtx)
		tracyCtx->BeforeUnlock();
#endif

	MutexUnlock(m_nHandle);
}

CEqSignal::CEqSignal(bool manualReset)
{
	SignalCreate(m_nHandle, manualReset); 
}

CEqSignal::~CEqSignal()
{
	SignalDestroy(m_nHandle);
}

void CEqSignal::Raise()
{
	SignalRaise(m_nHandle); 
}

void CEqSignal::Clear() 
{
	SignalClear(m_nHandle); 
}

bool CEqSignal::Wait(int timeout)
{
	return SignalWait(m_nHandle, timeout); 
}

//--------------------------------------------------------

CEqReadWriteLock::CEqReadWriteLock()
{
	ReadWriteLockCreate(m_nHandle);
}

CEqReadWriteLock::~CEqReadWriteLock()
{
	ReadWriteLockDestroy(m_nHandle);

#ifdef TRACY_ENABLE
	delete static_cast<tracy::SharedLockableCtx*>(Atomic::Load(m_tracyCtx));
	Atomic::Store(m_tracyCtx, static_cast<void*>(nullptr));
#endif
}

void CEqReadWriteLock::LockRead()
{
#ifdef TRACY_ENABLE
	if (tracy::SharedLockableCtx* tracyCtx = static_cast<tracy::SharedLockableCtx*>(Atomic::Load(m_tracyCtx)))
	{
		const bool reportObtain = tracyCtx->BeforeLockShared();
		ReadWriteLockRead(m_nHandle);
		if (reportObtain)
			tracyCtx->AfterLockShared();
		return;
	}
#endif

	ReadWriteLockRead(m_nHandle);

#ifdef TRACY_ENABLE
	// a read lock is shared, so creation races between threads: the context is published with
	// a compare-exchange, the losing thread discards its copy; the read lock that triggered
	// the creation is not reported
	if (ProfilerConnectedForEvents())
	{
		tracy::SharedLockableCtx* newCtx = new tracy::SharedLockableCtx(&s_tracyRwLockSrcloc);
		if (Atomic::CompareExchange<void>(m_tracyCtx, nullptr, static_cast<void*>(newCtx)) != nullptr)
			delete newCtx;
	}
#endif
}

void CEqReadWriteLock::UnlockRead()
{
#ifdef TRACY_ENABLE
	tracy::SharedLockableCtx* tracyCtx = static_cast<tracy::SharedLockableCtx*>(Atomic::Load(m_tracyCtx));
	if (tracyCtx)
		tracyCtx->BeforeUnlockShared();
#endif

	ReadWriteUnlockRead(m_nHandle);
}

bool CEqReadWriteLock::LockWrite(bool blocking)
{
#ifdef TRACY_ENABLE
	if (tracy::SharedLockableCtx* tracyCtx = static_cast<tracy::SharedLockableCtx*>(Atomic::Load(m_tracyCtx)))
	{
		if (blocking)
		{
			const bool reportObtain = tracyCtx->BeforeLock();
			const bool locked = ReadWriteLockWrite(m_nHandle, blocking);
			if (reportObtain)
				tracyCtx->AfterLock();
			return locked;
		}

		const bool locked = ReadWriteLockWrite(m_nHandle, blocking);
		tracyCtx->AfterTryLock(locked);
		return locked;
	}
#endif

	const bool locked = ReadWriteLockWrite(m_nHandle, blocking);

#ifdef TRACY_ENABLE
	// the lock that triggered the creation is not reported itself; the context is published
	// with a compare-exchange, the losing thread discards its copy
	if (locked && ProfilerConnectedForEvents())
	{
		tracy::SharedLockableCtx* newCtx = new tracy::SharedLockableCtx(&s_tracyRwLockSrcloc);
		if (Atomic::CompareExchange<void>(m_tracyCtx, nullptr, static_cast<void*>(newCtx)) != nullptr)
			delete newCtx;
	}
#endif

	return locked;
}

void CEqReadWriteLock::UnlockWrite()
{
#ifdef TRACY_ENABLE
	tracy::SharedLockableCtx* tracyCtx = static_cast<tracy::SharedLockableCtx*>(Atomic::Load(m_tracyCtx));
	if (tracyCtx)
		tracyCtx->BeforeUnlock();
#endif

	ReadWriteUnlockWrite(_Requires_lock_held_(m_nHandle) m_nHandle);
}


};
