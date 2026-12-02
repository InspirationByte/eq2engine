//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: egfCa and animCa script files: base scripts and command line batch
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ICommandLine.h"
#include "core/IFileSystem.h"
#include "utils/KeyValues.h"

#include "ScriptBatch.h"

static constexpr int EGF_SCRIPT_MAX_BASES = 16;

EGFScriptChain::~EGFScriptChain()
{
	for (KVSection* section : sections)
		delete section;
}

bool EGFScriptChain::Load(const char* scriptFileName)
{
	const EqString scriptDir = fnmPathStripName(scriptFileName);

	EqString fileName = scriptFileName;
	while (true)
	{
		const int loadedIdx = arrayFindIndexF(fileNames, [&fileName](const EqString& loadedName) {
			return !loadedName.CompareCaseIns(fileName);
		});

		if (loadedIdx != -1 || fileNames.numElem() > EGF_SCRIPT_MAX_BASES)
		{
			MsgError("%s: base script cycle at '%s'\n", scriptFileName, fileName.ToCString());
			return false;
		}

		KVSection* section = PPNew KVSection();
		if (!KV_LoadFromFile(fileName, -1, *section))
		{
			delete section;
			MsgError("Can't open %s\n", fileName.ToCString());
			return false;
		}

		fileNames.insert(fileName, 0);
		sections.insert(section, 0);

		const char* baseName = KV_GetValueString(section->FindSection("base"), 0, nullptr);
		if (!baseName)
			break;

		// all scripts of the chain share the source directory of the script
		if (fnmPathStripName(baseName).Length())
		{
			MsgError("%s: base script '%s' must be in the same directory\n", fileName.ToCString(), baseName);
			return false;
		}

		fileName = fnmPathCombine(scriptDir, baseName);
	}

	return true;
}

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

	// base scripts write nothing and are not compiled; a script that can't be loaded is compiled to report it
	Array<EqString> outputFiles(PP_SL);
	Array<EqString> compileScripts(PP_SL);
	for (const EqString& scriptFileName : scripts)
	{
		const int numOutputs = outputFiles.numElem();
		if (getOutputs(scriptFileName, outputFiles) && outputFiles.numElem() == numOutputs)
		{
			MsgInfo("Skipping base script '%s'\n", scriptFileName.ToCString());
			continue;
		}
		compileScripts.append(scriptFileName);
	}

	// one source control query for the outputs of the whole batch
	if (!outputDir)
		g_fileSystem->PrepareSourceControlFiles(outputFiles, SP_MOD);

	Array<EqString> failed(PP_SL);
	for (const EqString& scriptFileName : compileScripts)
	{
		MsgInfo("\n*** Compiling '%s'\n", scriptFileName.ToCString());
		if (!compile(scriptFileName, outputDir))
			failed.append(scriptFileName);
	}

	if (compileScripts.numElem() > 1)
		MsgInfo("\n*** Compiled %d of %d scripts\n", compileScripts.numElem() - failed.numElem(), compileScripts.numElem());

	for (const EqString& scriptFileName : failed)
		MsgError("FAILED: %s\n", scriptFileName.ToCString());

	return failed.numElem();
}
