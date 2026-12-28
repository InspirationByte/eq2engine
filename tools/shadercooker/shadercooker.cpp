//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Shader compiler batch utility
//////////////////////////////////////////////////////////////////////////////////

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

#include "core/core_common.h"
#include "core/IDkCore.h"
#include "core/ConVar.h"
#include "core/ICommandLine.h"
#include "core/IFileSystem.h"
#include "core/IEqCPUServices.h"
#include "core/platform/eqjobmanager.h"
#include "utils/KeyValues.h"

DECLARE_CVAR(__cheats, "1", "Enable cheats", CV_PROTECTED | CV_INVISIBLE);

void Usage()
{
	MsgWarning("USAGE:\n	shadercooker [-maxMemory <megabytes>] [-set <PARAMETER> <VALUE>] [-filter <shader name>] -target <target name>\n");
}

// Memory of the process in megabytes, measured with Slang 2026.24.2.
// Every thread has its own Slang session, it takes most of the memory and doesn't grow
static constexpr const int COOKER_THREAD_MEMORY = 256;
static constexpr const int COOKER_SHARED_MEMORY = 512;		// the code of the shaders which are not written yet

static int GetWorkerThreadCount()
{
	const int cpuCount = maMax(1, g_cpuCaps->GetCPUCount());

	const int maxMemoryArg = g_cmdLine->Find("-maxMemory");
	if (maxMemoryArg == -1)
		return cpuCount;

	const int maxMemory = atoi(g_cmdLine->GetArgumentsOf(maxMemoryArg));
	const int threadCount = maClamp((maxMemory - COOKER_SHARED_MEMORY) / COOKER_THREAD_MEMORY, 1, cpuCount);
	const int expectedMemory = COOKER_SHARED_MEMORY + threadCount * COOKER_THREAD_MEMORY;
	if (expectedMemory > maxMemory)
		MsgWarning("-maxMemory %d is too low, up to %d MB can be used\n", maxMemory, expectedMemory);

	return threadCount;
}

static int GetPeakMemoryMB()
{
#ifdef _WIN32
	PROCESS_MEMORY_COUNTERS counters{};
	GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters));
	return static_cast<int>(counters.PeakPagefileUsage >> 20);
#else
	rusage usage{};
	getrusage(RUSAGE_SELF, &usage);
	return static_cast<int>(usage.ru_maxrss >> 10);
#endif
}

extern void CookTarget(CEqJobManager& jobMng, const char* pszTargetName, const char* shaderNameFilter);
extern void SetVariable(const char* key, const char* value);

int main(int argc, char* argv[])
{
	Install_SpewFunction();

	CoreAppInitParameters appInitParams;
	appInitParams.appName = "shaderCooker";
	appInitParams.commandLine = ArrayCRef(argv, argc);
	g_eqCore->Init(appInitParams);

	MsgInfo("ShaderCooker - Eq2 offline shader compiler\n\n\n");
	MsgWarning("Copyright (c) Inspiration Byte 2009-2026\n");

	if(!g_fileSystem->Init(false))
		return -1;

	g_cmdLine->ExecuteCommandLine();

	ArrayCRef<EqString> args = g_cmdLine->GetParameters();
	if (args.numElem() <= 1)
	{
		Usage();
		getchar();
		return 0;
	}

	SetVariable("ENGINE_DIR", g_fileSystem->GetCurrentDataDirectory());
	SetVariable("GAME_DIR", g_fileSystem->GetCurrentGameDirectory());

	{
		EqString shaderFilter;

		const int threadCount = GetWorkerThreadCount();
		CEqJobManager jobMng("shadersJobs", threadCount, 65536);	// a job for every permutation of all shaders
		for (auto [i, argStr] : arrayEnumerate(args))
		{
			if(argStr[0] == '+')
				continue;

			if (!argStr.CompareCaseIns("-target"))
				CookTarget(jobMng, g_cmdLine->GetArgumentsOf(i), shaderFilter);
			else if (!argStr.CompareCaseIns("-filter"))
				shaderFilter = g_cmdLine->GetArgumentsOf(i);
			else if (!argStr.CompareCaseIns("-set"))
			{
				const char* keyValue[2];
				const int numValues = g_cmdLine->GetArgumentsOf(i, keyValue, elementsOf(keyValue));
				if (numValues != 2)
				{
					Msg("-set: key and value are required\n");
					continue;
				}
				SetVariable(keyValue[0], keyValue[1]);
			}
		}

		Msg("Used %d threads, %d MB of memory at peak\n", threadCount, GetPeakMemoryMB());
	}

	g_eqCore->Shutdown();

	return 0;
}

