//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: PPMem (Pee-Pee Memory) - a C++ memory allocation debugger
//				designed to detect memory leaks and allocation errors
//
//				PPMEM performs array outrange check in your allocations
//				to perform easy debugging (NOTE : there is only 4 bytes last for
//				checking, only for cycles). If engine crashes it will show in console
//				allocation that was out of range, so it could help in debugging.
//				For checking page call 'PrintAllocMap()' and all info will be print to
//				standard console output, or for checking whole space use 'PPMemInfo()'
//				that is attached to 'ppmem_stats' console command
//
//////////////////////////////////////////////////////////////////////////////////

// Tracy memory events. Only tracked blocks (allocated with a source line) are reported to the
// profiler, and every report has a matching free: alloc in PPInitAllocInternal, free in
// PPBeforeFreeAllocInternal, realloc as free of the old user pointer before it is released plus
// alloc of the new one after. Blocks are grouped by their source line in the Memory view
// (see PPTracyReportAlloc). Untracked blocks (plain CRT allocations) are not reported: a
// headerless block seen by PPFree can come both from untracked PPDAlloc and from plain
// operator new, so matching frees cannot be told apart and partial reporting breaks the
// memory map in the profiler (duplicate allocation events).
#include <tracy/Tracy.hpp>
#include "core/core_common.h"
#include "core/ppmem.h"

#ifndef PPMEM_DISABLED
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif
#endif

#ifndef PPMEM_DISABLED
#include "core/ConVar.h"
#include "core/ConCommand.h"
#include "core/IFileSystem.h"
#endif

constexpr const uint PPMEM_IDENT		   = MAKECHAR4('P','P','I','D');
constexpr const uint PPMEM_IDENT_FREED	   = MAKECHAR4('P','P','F','R');
constexpr const uint PPMEM_CHECKMARK	   = MAKECHAR4('P','P','M','E');
constexpr const uint PPMEM_CHECKMARK_FREED = MAKECHAR4('F','R','E','E');
constexpr const uint PPMEM_HEAD_MARKS = 8;
constexpr const uint PPMEM_TAIL_MARKS = 20;

constexpr const uint PPMEM_MAX_STAT_THREADS = 128;

struct PPMemState;

struct PPAllocInfo
{
	// identifies tracked block, placed far from user data so underflow damages check marks first
	uint			ident;
	uint			id;
	PPMemState*		state{nullptr};

	int64			size : 48;
	int64			alignment : 16;
	PPSourceLine	sl;

	uint			checkMarks[PPMEM_HEAD_MARKS];
};

// header size keeps user pointer aligned for any power of two alignment up to its size
static_assert(sizeof(PPAllocInfo) == 64, "PPAllocInfo size must be 64 bytes");

// allocation map
struct PPSrcCounter
{
	uint64 allocatedCount{ 0 };
	uint64 allocatedMem{ 0 };
	uint64 counter{ 0 };
	uint64 lastTimeStamp{ 0 };
	const char* tracyName{ nullptr };	// "file:line" pool name for Tracy, built on demand
};
using PPSourceCounterMap = Map<uint64, PPSrcCounter>;
using PPSourceMap = Map<const char*, const char*>;

struct PPMemStateList : public FixedArray<PPMemState*, PPMEM_MAX_STAT_THREADS> {};

static PPMemStateList* s_memStateList;
static PPMemStateList& PPGetStateList()
{
	static PPMemStateList s_memStates;
	s_memStateList = &s_memStates;
	return s_memStates;
}

static Threading::CEqMutex& PPGetStateMutex()
{
	static Threading::CEqMutex s_memStateMutex;
	return s_memStateMutex;
}

struct PPMemState
{
	void	OnAlloc(int64 size, PPSourceLine sl);
	void	OnFree(int64 size, PPSourceLine sl);

	PPSourceMap				sourceFileNameMap{ PPSourceLine::Empty() };
	PPSourceCounterMap		sourceCounterMap{ PPSourceLine::Empty() };
	CEqTimer				timer;

	uint64					numAllocs{ 0 };
	uint64					allocMemCounter = 0;
	uint					allocIdCounter = 0;
	bool					threadAlive{ true };
};

void PPMemState::OnAlloc(int64 size, PPSourceLine sl)
{
	++numAllocs;
	allocMemCounter += size;

	if (!sourceFileNameMap.find(sl.GetFileName()))
		sourceFileNameMap.insert(sl.GetFileName(), strdup(sl.GetFileName()));

	PPSrcCounter& cnt = sourceCounterMap[sl.data];
	++cnt.counter;
	++cnt.allocatedCount;
	cnt.allocatedMem += size;
	cnt.lastTimeStamp = timer.GetTimeMS();
}

void PPMemState::OnFree(int64 size, PPSourceLine sl)
{
	++numAllocs;
	allocMemCounter -= size;

	PPSrcCounter& cnt = sourceCounterMap[sl.data];
	--cnt.allocatedCount;
	cnt.allocatedMem -= size;
}

// State of the current thread. Blocks refer to the state after their thread has finished, so it is
// not deleted with the thread but given to the next new one: the list is limited by the number of
// threads running at the same time.
struct PPMemThreadState
{
	PPMemThreadState();
	~PPMemThreadState();

	PPMemState*	state{ nullptr };
};

PPMemThreadState::PPMemThreadState()
{
	Threading::CScopedMutex m(PPGetStateMutex());
	for (PPMemState* st : PPGetStateList())
	{
		if (st->threadAlive)
			continue;

		st->threadAlive = true;
		state = st;
		return;
	}

	state = new PPMemState();
	PPGetStateList().append(state);
}

PPMemThreadState::~PPMemThreadState()
{
	// the state is already deleted if the thread finishes after PPMemShutdown
	Threading::CScopedMutex m(PPGetStateMutex());
	for (PPMemState* st : PPGetStateList())
	{
		if (st == state)
			st->threadAlive = false;
	}
}

static PPMemState& PPGetState()
{
	static thread_local PPMemThreadState s_threadState;
	return *s_threadState.state;
}

#ifndef PPMEM_DISABLED

constexpr EqStringRef s_ppmemFullStatsCmd = "full";

DECLARE_CMD(ppmem_stats, "Memory info", CV_UNREGISTERED)
{
	bool fullStats = false;

	if (CMD_ARGC > 0 && CMD_ARGV(0) == s_ppmemFullStatsCmd)
		fullStats = true;

	PPMemInfo(fullStats);
}
DECLARE_CVAR(ppmem_breakOnAlloc, "-1", "Helps to catch allocation id at stack trace", CV_UNREGISTERED);
#endif

#if defined(CRT_DEBUG_ENABLED) && defined(_WIN32)

DECLARE_CMD(crtdebug_break_alloc, "Sets allocation ID to catch allocation", CV_UNREGISTERED)
{
	if(CMD_ARGC == 0)
	{
		Msg("now: %d\n", _crtBreakAlloc);
		return;
	}

	// don't print any message to console
	_crtBreakAlloc = atoi(CMD_ARGV(0).ToCString());
}

size_t _crtBreakAllocSize = -1;

int EqAllocHook( int allocType, void *userData, size_t size, int blockType, long requestNumber, const unsigned char *filename, int lineNumber)
{
	bool cond = (_crtBreakAlloc == requestNumber && _crtBreakAllocSize == size);

	return cond ? FALSE : TRUE;
}

#endif // defined(CRT_DEBUG_ENABLED) && defined(_WIN32)

void PPMemInit()
{
#ifndef PPMEM_DISABLED
	ConCommandBase::Register(&ppmem_stats);
	ConCommandBase::Register(&ppmem_breakOnAlloc);
#endif

#if defined(CRT_DEBUG_ENABLED) && defined(_WIN32)
	ConCommandBase::Register(&cmd_crtdebug_break_alloc);

	_CrtSetAllocHook(EqAllocHook);
#endif // defined(CRT_DEBUG_ENABLED) && defined(_WIN32)
}

void PPMemShutdown()
{
#ifndef PPMEM_DISABLED
    ConCommandBase::Unregister(&ppmem_stats);
    ConCommandBase::Unregister(&ppmem_breakOnAlloc);
#endif
#if defined(CRT_DEBUG_ENABLED) && defined(_WIN32)
	ConCommandBase::Unregister(&cmd_crtdebug_break_alloc);
#endif // defined(CRT_DEBUG_ENABLED) && defined(_WIN32)


	Threading::CScopedMutex m(PPGetStateMutex());
	for (PPMemState* st : PPGetStateList())
	{
		for (auto it = st->sourceFileNameMap.begin(); it; ++it)
			free((void*)*it);
		for (auto it = st->sourceCounterMap.begin(); it; ++it)
			free((void*)(*it).tracyName);
		delete st;
	}
	PPGetStateList().clear();
}

struct SLStat
{
	uint64 totalMem{ 0 };
	uint64 numAllocated{ 0 };
	uint64 allocCounter{ 0 };
	uint64 lastTimeStamp{ 0 };
	uint64 checkFailed{ 0 };
};

using PPMemSLStat = Map<uint64, SLStat>;

static void PPMemPlotAllocStatsCSV()
{
	FILE* statFile = fopen("logs/ppmemstat.csv", "w");
	if (!statFile)
	{
		MsgError("Failed to write ppmemstat.csv");
		return;
	}

	fprintf(statFile, "Source,Allocated,Alloc_Counter,Alloc_Last_Timestamp,Alloc_Check_Fail,Total_Mem\n");

	Threading::CScopedMutex m(PPGetStateMutex());

	PPMemSLStat allocCounter{ PPSourceLine::Empty() };
	PPSourceMap allocSourceNames{ PPSourceLine::Empty() };
	for (PPMemState* st : PPGetStateList())
	{
		for (auto it = st->sourceCounterMap.begin(); it; ++it)
		{
			SLStat& slStat = allocCounter[it.key()];
			const PPSrcCounter& srcCounter = *it;

			slStat.allocCounter = srcCounter.counter;
			slStat.lastTimeStamp = srcCounter.lastTimeStamp;
			slStat.totalMem += srcCounter.allocatedMem;
			slStat.numAllocated++;

			const PPSourceLine sl = *(PPSourceLine*)&it.key();
			const char* filename = st->sourceFileNameMap[sl.GetFileName()];
			allocSourceNames.insert(sl.GetFileName(), filename);
		}
	}

	for (auto it = allocCounter.begin(); !it.atEnd(); ++it)
	{
		const SLStat& stat = *it;
		const PPSourceLine sl = *(PPSourceLine*)&it.key();

		const char* filename = allocSourceNames[sl.GetFileName()];
		const int fileLine = sl.GetLine();

		fprintf(statFile, "\"%s:%d\",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n", filename, fileLine, stat.numAllocated, stat.allocCounter, stat.lastTimeStamp, stat.checkFailed, stat.totalMem);
	}

	fclose(statFile);
}

// Printing the statistics and tracked memory usage
void PPMemInfo(bool saveStatFile)
{
#if !defined(PPMEM_DISABLED)
	if (saveStatFile)
	{
		PPMemPlotAllocStatsCSV();
		return;
	}

	size_t totalUsage = 0;
	uint64 numAllocs = 0;

	Threading::CScopedMutex m(PPGetStateMutex());

	// currently allocated items
	for (PPMemState* st : PPGetStateList())
	{
		MsgInfo("State %" PRIu64 " allocactions, mem usage: %llu bytes (%.2f MB)\n", st->numAllocs, st->allocMemCounter, (st->allocMemCounter / 1024.0f) / 1024.0f);
		totalUsage += st->allocMemCounter;
		numAllocs += st->numAllocs;
	}

	MsgInfo("Total %" PRIu64 " allocactions, mem usage: %llu bytes (%.2f MB)\n", numAllocs, totalUsage, (totalUsage / 1024.0f) / 1024.0f);
#endif // !PPMEM_DISABLED
}

IEXPORTS size_t	PPMemGetUsage()
{
#ifdef PPMEM_DISABLED
	return 0;
#else
	uint64 memCounterTotal = 0;
	for (PPMemState* st : PPGetStateList())
		memCounterTotal += st->allocMemCounter;

	return memCounterTotal;
#endif
}

#ifdef _WIN32

#if defined(CRT_DEBUG_ENABLED)
#	define PPInternalMalloc(s)				_malloc_dbg(s, _NORMAL_BLOCK, pszFileName, nLine)
#	define PPInternalReAlloc(p, s)			_realloc_dbg(p, s, _NORMAL_BLOCK, pszFileName, nLine)
#	define PPInternalAlignedMalloc(s, a)	_aligned_malloc_dbg(s, a, pszFileName, nLine)
#else
#	define PPInternalMalloc(s)				malloc(s)
#	define PPInternalReAlloc(p, s)			realloc(p, s)
#	define PPInternalAlignedMalloc(s, a)	_aligned_malloc(s, a)
#endif

#define PPInternalFree			free
#define PPInternalAlignedFree	_aligned_free

#else

#define PPInternalMalloc(s)		malloc(s)
#define PPInternalReAlloc(p, s)	realloc(p, s)

void* PPInternalAlignedMalloc(size_t size, size_t alignment)
{
	// posix_memalign needs a multiple of the pointer size, _aligned_malloc takes any power of two
	void* block = nullptr;
	if (posix_memalign(&block, maMax(alignment, sizeof(void*)), size) != 0)
		return nullptr;
	return block;
}

#define PPInternalFree			free
#define PPInternalAlignedFree	free

#endif // _WIN32

// returns number of damaged bytes in check marks
static int PPMemCmpCheckmarks(const ubyte* x, int numMarks)
{
	const uint checkmark = PPMEM_CHECKMARK;
	const ubyte* y = (ubyte*)&checkmark;

	int diff = 0;
	for (size_t i = 0; i < numMarks * sizeof(uint); i++)
		diff += (x[i] != y[i & 3]);

	return diff;
}

static void PPMemFillCheckmarks(uint* marks, int numMarks, uint value)
{
	for (int i = 0; i < numMarks; ++i)
		marks[i] = value;
}

static void PPMemCheckBlock(const PPAllocInfo* allocInfo)
{
	const uint* tailCheckMarks = reinterpret_cast<const uint*>(reinterpret_cast<const ubyte*>(allocInfo + 1) + allocInfo->size);

	const int headDiff = PPMemCmpCheckmarks(reinterpret_cast<const ubyte*>(allocInfo->checkMarks), PPMEM_HEAD_MARKS);
	const int tailDiff = PPMemCmpCheckmarks(reinterpret_cast<const ubyte*>(tailCheckMarks), PPMEM_TAIL_MARKS);
	ASSERT_MSG(headDiff == 0, "buffer underflow by %d bytes of %s:%d, investigate with ASAN", headDiff, allocInfo->sl.GetFileName(), allocInfo->sl.GetLine());
	ASSERT_MSG(tailDiff == 0, "buffer overflow by %d bytes of %s:%d, investigate with ASAN", tailDiff, allocInfo->sl.GetFileName(), allocInfo->sl.GetLine());
}

#ifndef PPMEM_DISABLED

// smallest page size of supported platforms, larger pages are aligned to it too
constexpr const uintptr_t PPMEM_PAGE_SIZE = 4096;

// Pool names of the memory reported to Tracy: "file:line" of the allocation source line. The
// profiler reads the name string contents through the pointer some time after the event is
// queued (string transfer query), so the strings must stay valid until then: the names are
// kept in the source line counters (keyed the same way) and freed in PPMemShutdown.
//
// true when the profiler is running and accepts memory events
static bool PPMemTracyConnected()
{
#if defined(TRACY_ENABLE) && defined(TRACY_ON_DEMAND)
	return tracy::ProfilerAvailable() && tracy::GetProfiler().IsConnected();
#elif defined(TRACY_ENABLE)
	return tracy::ProfilerAvailable();
#else
	return false;
#endif
}

// returns the pool name for the source line, building it on first use; the counters entry for
// the source line already exists at this point, created by OnAlloc/OnFree
static const char* PPMemTracyName(PPMemState& st, const PPSourceLine& sl)
{
	PPSrcCounter& cnt = st.sourceCounterMap[sl.data];

	if (!cnt.tracyName)
	{
		char name[256];
		snprintf(name, sizeof(name), "%s:%d", sl.GetFileName(), sl.GetLine());
		cnt.tracyName = strdup(name);
	}

	return cnt.tracyName;
}

// reports an allocation/free of a tracked block, grouping blocks by their source line in the
// Memory view; the state is the one the source line counters live in (the allocating thread's
// state), so the name lookup never inserts
static void PPTracyReportAlloc(void* ptr, size_t size, PPMemState& st, const PPSourceLine& sl)
{
	if (!PPMemTracyConnected())
		return;

	TracyAllocN(ptr, size, PPMemTracyName(st, sl));
}

static void PPTracyReportFree(void* ptr, PPMemState& st, const PPSourceLine& sl)
{
	if (!PPMemTracyConnected())
		return;

	TracyFreeN(ptr, PPMemTracyName(st, sl));
}

static bool PPMemIsPageReadable(const void* addr)
{
#ifdef _WIN32
	MEMORY_BASIC_INFORMATION memInfo;
	if (!VirtualQuery(addr, &memInfo, sizeof(memInfo)))
		return false;
	return memInfo.State == MEM_COMMIT && !(memInfo.Protect & (PAGE_NOACCESS | PAGE_GUARD));
#else
	const uintptr_t pageSize = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
	void* page = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(addr) & ~(pageSize - 1));
	unsigned char residency = 0;
	return mincore(page, 1, &residency) == 0;
#endif
}

// returns header of tracked block or nullptr for memory allocated without tracking
static PPAllocInfo* PPMemGetAllocInfo(void* ptr)
{
	if (ptr == nullptr)
		return nullptr;

	PPAllocInfo* allocInfo = reinterpret_cast<PPAllocInfo*>(ptr) - 1;

	// only the header size is read before the block. It may start on the previous page which untracked
	// block doesn't own, check the page before any reading
	const uintptr_t headerPage = reinterpret_cast<uintptr_t>(allocInfo) & ~(PPMEM_PAGE_SIZE - 1);
	const uintptr_t userPage = reinterpret_cast<uintptr_t>(ptr) & ~(PPMEM_PAGE_SIZE - 1);
	if (headerPage != userPage && !PPMemIsPageReadable(allocInfo))
		return nullptr;

	if (allocInfo->ident != PPMEM_IDENT)
		return nullptr;

	// memory before an untracked block can match ident by accident (low half of a stale pointer), while
	// the header of a damaged block still refers to an existing state. States are deleted at shutdown
	const bool isMarkValid = allocInfo->checkMarks[PPMEM_HEAD_MARKS - 1] == PPMEM_CHECKMARK;
	const PPMemStateList& stateList = PPGetStateList();
	if (!isMarkValid && !stateList.isEmpty() && arrayFindIndex(stateList, allocInfo->state) == -1)
		return nullptr;

	return allocInfo;
}

static void PPBeforeFreeAllocInternal(PPAllocInfo* allocInfo)
{
	PPMemCheckBlock(allocInfo);

	if (!PPGetStateList().isEmpty())
	{
		PPMemState& st = *allocInfo->state;

		// report the user pointer before the block is actually released: realloc frees the
		// block inside, so reporting after the call would race with allocations of other
		// threads reusing the address
		PPTracyReportFree(allocInfo + 1, st, allocInfo->sl);

		st.OnFree(allocInfo->size, allocInfo->sl);
	}

	// set check marks to indicate freed mem regions
	allocInfo->ident = PPMEM_IDENT_FREED;
	uint* tailCheckMarks = reinterpret_cast<uint*>(reinterpret_cast<ubyte*>(allocInfo + 1) + allocInfo->size);
	PPMemFillCheckmarks(allocInfo->checkMarks, PPMEM_HEAD_MARKS, PPMEM_CHECKMARK_FREED);
	PPMemFillCheckmarks(tailCheckMarks, PPMEM_TAIL_MARKS, PPMEM_CHECKMARK_FREED);
}

#endif // !PPMEM_DISABLED

IEXPORTS void PPDCheck(void* ptr)
{
#ifndef PPMEM_DISABLED
	PPAllocInfo* allocInfo = PPMemGetAllocInfo(ptr);
	if (!allocInfo)
		return;

	PPMemCheckBlock(allocInfo);
#endif
}

#ifndef PPMEM_DISABLED
static void* PPInitAllocInternal(void* alloc, size_t size, size_t alignment, const PPSourceLine& sl)
{
	if (!alloc)
	{
		ASSERT_FAIL("alloc: no mem left");
		return nullptr;
	}

	void* userPtr = reinterpret_cast<ubyte*>(alloc) + maMax(sizeof(PPAllocInfo), alignment);
	PPAllocInfo* allocInfo = reinterpret_cast<PPAllocInfo*>(userPtr) - 1;

	PPMemState& st = PPGetState();

	// actual pointer address
	{
		allocInfo->sl = sl;
		allocInfo->size = size;
		allocInfo->alignment = alignment;
		allocInfo->id = Atomic::Increment(st.allocIdCounter);
		allocInfo->state = &st;

		allocInfo->ident = PPMEM_IDENT;
		uint* tailCheckMarks = reinterpret_cast<uint*>(reinterpret_cast<ubyte*>(userPtr) + size);
		PPMemFillCheckmarks(allocInfo->checkMarks, PPMEM_HEAD_MARKS, PPMEM_CHECKMARK);
		PPMemFillCheckmarks(tailCheckMarks, PPMEM_TAIL_MARKS, PPMEM_CHECKMARK);
	}

	st.OnAlloc(allocInfo->size, sl);

	if( ppmem_breakOnAlloc.GetInt() != -1 && allocInfo->id == (uint)ppmem_breakOnAlloc.GetInt())
		ASSERT_FAIL("PPDAlloc: Break on allocation id=%d", allocInfo->id);

	PPTracyReportAlloc(userPtr, size, st, sl);

	return userPtr;
}
#endif // !PPMEM_DISABLED

// allocated debuggable memory block
void* PPDAlloc(size_t size, const PPSourceLine& sl)
{
#ifdef PPMEM_DISABLED
	void* mem = PPInternalMalloc(size);
	ASSERT_MSG(mem, "No mem left");
	return mem;
#else

	if (sl.data == 0) 
	{
		void* mem = PPInternalMalloc(size);
		ASSERT_MSG(mem, "alloc: no mem left");
		
		return mem;
	}

	void* alloc = PPInternalMalloc(sizeof(PPAllocInfo) + size + sizeof(uint) * PPMEM_TAIL_MARKS);
	return PPInitAllocInternal(alloc, size, 0, sl);
#endif // PPMEM_DISABLED
}

void* PPDAlignedAlloc(size_t size, size_t alignment, const PPSourceLine& sl)
{
#ifdef PPMEM_DISABLED
	void* mem = PPInternalMalloc(size);
	ASSERT_MSG(mem, "No mem left");
	return mem;
#else

	if (sl.data == 0) 
	{
		void* mem = PPInternalAlignedMalloc(size, alignment);
		ASSERT_MSG(mem, "alloc: no mem left");
		
		return mem;	
	}

	const size_t alignedAllocInfoSize = maMax(sizeof(PPAllocInfo), alignment);

	void* alloc = PPInternalAlignedMalloc(alignedAllocInfoSize + size + sizeof(uint) * PPMEM_TAIL_MARKS, alignment);
	return PPInitAllocInternal(alloc, size, alignment, sl);
#endif // PPMEM_DISABLED
}

// reallocates memory block
void* PPDReAlloc( void* ptr, size_t size, const PPSourceLine& sl )
{
#ifdef PPMEM_DISABLED
	void* mem = realloc(ptr, size);
	ASSERT_MSG(mem, "alloc: no mem left");

	return mem;
#else
	if (ptr == nullptr)
	{
		return PPDAlloc(size, sl);
	}

	// tracking is a property of the block chosen when it was allocated, reallocation keeps it:
	// untracked block stays untracked (its size is unknown to copy into tracked one),
	// tracked block stays tracked even when source line is not provided
	PPAllocInfo* oldAllocInfo = PPMemGetAllocInfo(ptr);
	if (!oldAllocInfo)
	{
		void* mem = PPInternalReAlloc(ptr, size);
		ASSERT_MSG(mem, "realloc: no mem left!");
		
		return mem;
	}

	ASSERT_MSG(oldAllocInfo->alignment == 0, "ReAlloc used on aligned allocation - not supported yet");

	PPMemState& r_st = *oldAllocInfo->state;

	// keep allocation attributed to its original place if caller has no source line
	const PPSourceLine newSl = sl.data ? sl : oldAllocInfo->sl;

	// treat it as like deallocation
	// as realloc might change the pointer
	// (the Tracy free event for the old user pointer is reported inside)
	PPBeforeFreeAllocInternal(oldAllocInfo);

	PPAllocInfo* allocInfo = (PPAllocInfo*)PPInternalReAlloc((void*)oldAllocInfo, sizeof(PPAllocInfo) + size + sizeof(uint) * PPMEM_TAIL_MARKS);
	if (!allocInfo)
	{
		ASSERT_FAIL("realloc: no mem left!");

		// old block is still valid
		r_st.OnAlloc(oldAllocInfo->size, oldAllocInfo->sl);
		return nullptr;
	}

	PPMemState& st = PPGetState();

	// actual pointer address
	void* newUserPtr = allocInfo + 1;
	{
		allocInfo->id = Atomic::Increment(st.allocIdCounter);
		allocInfo->state = &st;
		allocInfo->size = size;
		allocInfo->sl = newSl;
		allocInfo->ident = PPMEM_IDENT;

		uint* tailCheckMarks = reinterpret_cast<uint*>(reinterpret_cast<ubyte*>(newUserPtr) + size);
		PPMemFillCheckmarks(allocInfo->checkMarks, PPMEM_HEAD_MARKS, PPMEM_CHECKMARK);
		PPMemFillCheckmarks(tailCheckMarks, PPMEM_TAIL_MARKS, PPMEM_CHECKMARK);
	}

	st.OnAlloc(allocInfo->size, allocInfo->sl);

	PPTracyReportAlloc(newUserPtr, size, st, newSl);

	return newUserPtr;
#endif // PPMEM_DISABLED
}

void PPFree(void* ptr)
{
#ifdef PPMEM_DISABLED
	PPInternalFree(ptr);
#else

	if(ptr == nullptr)
		return;

	PPAllocInfo* allocInfo = PPMemGetAllocInfo(ptr);
	if(!allocInfo)
	{
		PPInternalFree(ptr);
		return;
	}

	ASSERT_MSG(allocInfo->alignment == 0, "Misuse of Free on aligned allocation");
	PPBeforeFreeAllocInternal(allocInfo);

	PPInternalFree(allocInfo);
#endif // PPMEM_DISABLED
}

void PPAlignedFree(void* ptr)
{
#ifdef PPMEM_DISABLED
	PPInternalAlignedFree(ptr);
#else

	if(ptr == nullptr)
		return;

	PPAllocInfo* allocInfo = PPMemGetAllocInfo(ptr);
	if(!allocInfo)
	{
		PPInternalAlignedFree(ptr);
		return;
	}

	ASSERT_MSG(allocInfo->alignment != 0, "Misuse of Free on unaligned allocation");

	void* alignedAlloc = reinterpret_cast<ubyte*>(ptr) - maMax(sizeof(PPAllocInfo), size_t(allocInfo->alignment));
	PPBeforeFreeAllocInternal(allocInfo);

	PPInternalAlignedFree(alignedAlloc);
#endif // PPMEM_DISABLED
}