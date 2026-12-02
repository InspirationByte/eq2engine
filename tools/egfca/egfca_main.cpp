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

#include "egf/EGFGenerator.h"
#include "egf/ScriptBatch.h"
#include "utils/KeyValues.h"

DECLARE_CVAR(__cheats, "1", "Enable cheats", CV_PROTECTED | CV_INVISIBLE);

// the model and, with physics objects, its physics data
static bool EGFCaScriptOutputs(const char* scriptFileName, Array<EqString>& outputFiles)
{
	ModelScriptDesc script;
	if (!EGFLoadScriptDesc(scriptFileName, script))
		return false;

	if (script.modelFileName.Length() == 0)
		return true;

	outputFiles.append(script.modelFileName);
	if (script.physics.numElem())
		outputFiles.append(fnmPathApplyExt(script.modelFileName, "pod"));
	return true;
}

static bool CompileESCScript(const char* filename, const char* outputDir)
{
	CEGFGenerator generator;
	if (outputDir)
		generator.SetOutputDir(outputDir);

	// preprocess scripts
	if(!generator.InitFromKeyValues(filename))
		return false;

	// generate EGF file
	if(!generator.GenerateEGF())
		return false;

	// generate POD file
	if(!generator.GeneratePOD())
		return false;

	return true;
}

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

	ArrayCRef<EqString> args = g_cmdLine->GetParameters();
	if (args.numElem() <= 1)
	{
		MsgError("example: egfca <script.esc | directory> [<...>] [-outputDir <dir>]\n");
		getchar();
		return 0;
	}

	const int numFailed = EGFCompileScriptBatch("esc", EGFCaScriptOutputs, CompileESCScript);
	if (numFailed)
		getchar();

	g_eqCore->Shutdown();
	return numFailed ? 1 : 0;
}
