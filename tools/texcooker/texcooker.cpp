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
	MsgWarning("USAGE:\n	texcooker -target <target name> [-material <source material name>]... [-materialList <file>]... [-noatlases] [-nofonts]\n");
}

// one source material name per line, '//' comments
static void texCookLoadMaterialList(const char* fileName, Array<EqString>& materials)
{
	IFileStreamPtr stream = g_fileSystem->Open(fileName, FS_OPEN_READ);
	if (!stream)
	{
		MsgError("Can't open material list '%s'\n", fileName);
		return;
	}

	Array<char> buffer(PP_SL);
	buffer.setNum(stream->GetSize());
	stream->Read(buffer.ptr(), 1, buffer.numElem());
	const EqString text(buffer.ptr(), buffer.numElem());

	int lineStart = 0;
	while (lineStart < text.Length())
	{
		int lineEnd = text.Find("\n", false, lineStart);
		if (lineEnd == -1)
			lineEnd = text.Length();

		EqStringRef line = text.Mid(lineStart, lineEnd - lineStart);
		lineStart = lineEnd + 1;

		const int commentIdx = line.Find("//");
		if (commentIdx != -1)
			line = line.Left(commentIdx);

		line = line.TrimSpaces();
		if (line.Length())
			materials.append(line);
	}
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
		else if (!args[i].CompareCaseIns("-materialList") && g_cmdLine->GetArgumentsOf(i))
			texCookLoadMaterialList(g_cmdLine->GetArgumentsOf(i), materials);
		else if (!args[i].CompareCaseIns("-noatlases"))
			options.atlases = false;
		else if (!args[i].CompareCaseIns("-nofonts"))
			options.fonts = false;
	}
	options.materials = materials;

	CEqJobManager jobMng("shadersJobs", maMax(4, g_cpuCaps->GetCPUCount()), 16384);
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

