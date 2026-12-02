//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description:
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IDkCore.h"
#include "core/IFileSystem.h"
#include "core/ICommandLine.h"
#include "core/ConVar.h"

#include "egf/MotionPackageGenerator.h"
#include "egf/ScriptBatch.h"
#include "utils/KeyValues.h"
#include "egf/model.h"


DECLARE_CVAR(__cheats, "1", "Enable cheats", CV_PROTECTED | CV_INVISIBLE);

static bool AnimCaScriptOutputs(const char* scriptFileName, Array<EqString>& outputFiles)
{
	MotionScriptDesc scriptDesc;
	if (!EGFLoadScriptDesc(scriptFileName, scriptDesc))
		return false;

	if (scriptDesc.package.Length())
		outputFiles.append(scriptDesc.package);
	return true;
}

static bool AnimCaCompileScript(const char* scriptFileName, const char* outputDir)
{
	CMotionPackageGenerator generator;
	return generator.CompileScript(scriptFileName, outputDir);
}

int main(int argc, char **argv)
{
	Install_SpewFunction();

	CoreAppInitParameters appInitParams;
	appInitParams.appName = "animCa";
	appInitParams.commandLine = ArrayCRef(argv, argc);
	g_eqCore->Init(appInitParams);

	Install_SpewFunction();

	MsgInfo("ANIMCA, a command-line utility to compile motion packages for EGF models\n");
	MsgWarning("Copyright (c) Inspiration Byte 2009-2026\n");

	// Filesystem is first!
	if(!g_fileSystem->Init(false))
		return -1;

	g_cmdLine->ExecuteCommandLine();

	ArrayCRef<EqString> args = g_cmdLine->GetParameters();
	if (args.numElem() <= 1)
	{
		MsgError("example: animca <script.asc | directory> [<...>] [-outputDir <dir>]\n");
		getchar();
		return 0;
	}

	const int numFailed = EGFCompileScriptBatch("asc", AnimCaScriptOutputs, AnimCaCompileScript);
	if (numFailed)
		getchar();

	g_eqCore->Shutdown();
	return numFailed ? 1 : 0;
}
