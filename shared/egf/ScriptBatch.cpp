//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: command line batch of the egfCa and animCa scripts
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ICommandLine.h"
#include "core/IFileSystem.h"
#include "utils/KeyValues.h"

#include "ScriptBatch.h"

static void ScriptBatchCollectDir(const EqString& dirPath, EqStringRef ext, Array<EqString>& scripts)
{
	CFileSystemFind fsFind(fnmPathCombine(dirPath, "*"), SP_ROOT);
	while (fsFind.Next())
	{
		const EqStringRef name = fsFind.GetPath();
		if (name[0] == '.')
			continue;

		const EqString path = fnmPathCombine(dirPath, name);
		if (fsFind.IsDirectory())
			ScriptBatchCollectDir(path, ext, scripts);
		else if (!fnmPathExtractExt(name).CompareCaseIns(ext))
			scripts.append(path);
	}
}

static void ScriptBatchCollect(EqStringRef ext, Array<EqString>& scripts)
{
	ArrayCRef<EqString> args = g_cmdLine->GetParameters();
	for (int i = 0; i < args.numElem(); ++i)
	{
		const EqString& arg = args[i];
		if (arg[0] == '+' || arg[0] == '-')
			continue;

		if (!fnmPathExtractExt(arg).CompareCaseIns(ext))
		{
			scripts.append(arg);
			continue;
		}

		const bool optionValue = i > 0 && args[i - 1][0] == '-';
		if (!optionValue && g_fileSystem->DirExist(arg, SP_ROOT))
			ScriptBatchCollectDir(arg, ext, scripts);
	}
}

int EGFCompileScriptBatch(const char* ext, EGFScriptOutputsFunc getOutputs, EGFScriptCompileFunc compile)
{
	Array<EqString> scripts(PP_SL);
	ScriptBatchCollect(ext, scripts);

	if (scripts.isEmpty())
	{
		MsgError("No .%s scripts specified\n", ext);
		return 0;
	}

	const int outputDirArg = g_cmdLine->Find("-outputDir");
	const char* outputDir = nullptr;
	if (outputDirArg != -1)
		g_cmdLine->GetArgumentsOf(outputDirArg, &outputDir, 1);

	SourceControlScope scScope("+auto $APP_NAME$");

	// one source control query for the outputs of the whole batch
	if (!outputDir)
	{
		Array<EqString> outputFiles(PP_SL);
		for (const EqString& scriptFileName : scripts)
		{
			KVSection script;
			if (KV_LoadFromFile(scriptFileName, -1, script))
				getOutputs(script, outputFiles);
		}
		g_fileSystem->PrepareSourceControlFiles(outputFiles, SP_MOD);
	}

	Array<EqString> failed(PP_SL);
	for (const EqString& scriptFileName : scripts)
	{
		MsgInfo("\n*** Compiling '%s'\n", scriptFileName.ToCString());
		if (!compile(scriptFileName, outputDir))
			failed.append(scriptFileName);
	}

	if (scripts.numElem() > 1)
		MsgInfo("\n*** Compiled %d of %d scripts\n", scripts.numElem() - failed.numElem(), scripts.numElem());

	for (const EqString& scriptFileName : failed)
		MsgError("FAILED: %s\n", scriptFileName.ToCString());

	return failed.numElem();
}
