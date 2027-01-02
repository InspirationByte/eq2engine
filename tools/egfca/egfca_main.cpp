//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description:
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IDkCore.h"
#include "core/ICommandLine.h"
#include "core/ConCommand.h"
#include "core/ConVar.h"
#include "core/IFileSystem.h"

#include "egf/model.h"
#include "egf/ScriptBatch.h"

DECLARE_CVAR(__cheats, "1", "Enable cheats", CV_PROTECTED | CV_INVISIBLE);

int main(int argc, char **argv)
{
	Install_SpewFunction();

	CoreAppInitParameters appInitParams;
	appInitParams.appName = "egfCa";
	appInitParams.commandLine = ArrayCRef(argv, argc);
	g_eqCore->Init(appInitParams);

	MsgInfo("EGFCA, a command-line utility to compile  model scripts (esc)\n");
	MsgInfo("Generates EGF of version %d\n", EQUILIBRIUM_MODEL_VERSION);
	MsgWarning("Copyright (c) Inspiration Byte 2009-2026\n");

	if(!g_fileSystem->Init(false))
		return -1;

	g_cmdLine->ExecuteCommandLine();

	Array<EqString> scripts(PP_SL);
	EGFCollectScriptBatch("esc", scripts);
	if (scripts.isEmpty())
	{
		MsgError("example: egfca <script.esc | directory> [<...>] [-outputDir <dir>]\n");
		getchar();
		return 0;
	}

	const int numFailed = EGFCompileScriptBatch(scripts);
	if (numFailed)
		getchar();

	g_eqCore->Shutdown();
	return numFailed ? 1 : 0;
}
