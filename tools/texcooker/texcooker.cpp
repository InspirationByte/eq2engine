//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Atlas packer - core and control
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IDkCore.h"
#include "core/ICommandLine.h"
#include "core/IFileSystem.h"
#include "core/IEqCPUServices.h"
#include "core/platform/eqjobmanager.h"
#include "texcooker_defs.h"

void Usage()
{
	MsgWarning("USAGE:\n	texcooker -target <target name> [-material <source material name>]... [-noatlases] [-nofonts]\n");
}

int main(int argc, char* argv[])
{
	Install_SpewFunction();

	CoreAppInitParameters appInitParams;
	appInitParams.appName = "texCooker";
	appInitParams.commandLine = ArrayCRef(argv, argc);
	g_eqCore->Init(appInitParams);

	MsgInfo("TexCooker - Platform-Specific material/texture converter utility\n\n\n");
	MsgWarning("Copyright (c) Inspiration Byte 2009-2026\n");

	if(!g_fileSystem->Init(false))
		return -1;

	ArrayCRef<EqString> args = g_cmdLine->GetParameters();
	if(args.numElem() <= 1)
	{
		Usage();
		getchar();
		return 0;
	}

	// options apply to every target
	Array<EqString> materials(PP_SL);
	CookOptions options;
	for (int i = 0; i < args.numElem(); i++)
	{
		if (!args[i].CompareCaseIns("-material") && g_cmdLine->GetArgumentsOf(i))
			materials.append(g_cmdLine->GetArgumentsOf(i));
		else if (!args[i].CompareCaseIns("-noatlases"))
			options.atlases = false;
		else if (!args[i].CompareCaseIns("-nofonts"))
			options.fonts = false;
	}
	options.materials = materials;

	CEqJobManager jobMng("shadersJobs", max(4, g_cpuCaps->GetCPUCount()), 16384);
	for (int i = 0; i < args.numElem(); i++)
	{
		EqStringRef argStr = args[i];
		if(argStr[0] == '+')
			continue;

		if (!argStr.CompareCaseIns("-target"))
			CookTarget(g_cmdLine->GetArgumentsOf(i), options, jobMng);
	}

	g_eqCore->Shutdown();

	return 0;
}

