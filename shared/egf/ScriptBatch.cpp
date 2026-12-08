//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: egfCa and animCa script files: base scripts, compiling, command line batch
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ICommandLine.h"
#include "core/IFileSystem.h"
#include "utils/KeyValues.h"

#include "ScriptBatch.h"
#include "EGFGenerator.h"
#include "MotionPackageGenerator.h"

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

static bool scriptBatchIsMotionScript(const char* scriptFileName)
{
	return !fnmPathExtractExt(scriptFileName).CompareCaseIns("asc");
}

void EGFModelScriptOutputs(const ModelScriptDesc& script, Array<EqString>& outputFiles)
{
	// the model and, with physics objects, its physics data, with skins the skins
	if (script.modelFileName.Length())
	{
		outputFiles.append(script.modelFileName);
		if (script.physics.numElem())
			outputFiles.append(fnmPathApplyExt(script.modelFileName, s_egfPhysicsObjectExt));
		if (script.skins.numElem())
			outputFiles.append(fnmPathApplyExt(script.modelFileName, s_egfSkinExt));
	}
}

void EGFMotionScriptOutputs(const MotionScriptDesc& script, Array<EqString>& outputFiles)
{
	if (script.package.Length())
		outputFiles.append(script.package);
}

bool EGFScriptOutputs(const char* scriptFileName, Array<EqString>& outputFiles)
{
	if (scriptBatchIsMotionScript(scriptFileName))
	{
		MotionScriptDesc script;
		if (!EGFLoadScriptDesc(scriptFileName, script))
			return false;

		EGFMotionScriptOutputs(script, outputFiles);
		return true;
	}

	ModelScriptDesc script;
	if (!EGFLoadScriptDesc(scriptFileName, script))
		return false;

	EGFModelScriptOutputs(script, outputFiles);
	return true;
}

static CMemoryStream& scriptBatchOutputFile(Array<EGFScriptOutputFile>& outputFiles, const char* fileName)
{
	EGFScriptOutputFile& outputFile = outputFiles.append();
	outputFile.fileName = fileName;
	outputFile.data = CRefPtr_new(CMemoryStream, PP_SL);
	outputFile.data->Open(FS_OPEN_WRITE | FS_OPEN_READ, nullptr, 0);
	return *outputFile.data;
}

bool EGFCompileModelScript(const ModelScriptDesc& script, const char* sourcePath, Array<EGFScriptOutputFile>& outputFiles)
{
	CEGFGenerator generator;
	generator.SetRefsPath(sourcePath);
	if (!generator.InitFromDesc(script))
		return false;

	if (!generator.GenerateEGF(&scriptBatchOutputFile(outputFiles, generator.GetOutputFilename())))
		return false;

	if (generator.HasPhysics())
		generator.GeneratePOD(&scriptBatchOutputFile(outputFiles, fnmPathApplyExt(generator.GetOutputFilename(), s_egfPhysicsObjectExt)));

	if (generator.HasSkins())
		generator.GenerateSkins(&scriptBatchOutputFile(outputFiles, fnmPathApplyExt(generator.GetOutputFilename(), s_egfSkinExt)));
	return true;
}

bool EGFCompileMotionScript(const MotionScriptDesc& script, const char* sourcePath, Array<EGFScriptOutputFile>& outputFiles)
{
	CMotionPackageGenerator generator;
	if (!generator.Generate(script, sourcePath))
		return false;

	generator.WriteAnimationPackage(&scriptBatchOutputFile(outputFiles, script.package));
	return true;
}

bool EGFCompileScriptFiles(const char* scriptFileName, Array<EGFScriptOutputFile>& outputFiles)
{
	const EqString sourcePath = fnmPathStripName(scriptFileName);
	if (scriptBatchIsMotionScript(scriptFileName))
	{
		MotionScriptDesc script;
		return EGFLoadScriptDesc(scriptFileName, script) && EGFCompileMotionScript(script, sourcePath, outputFiles);
	}

	ModelScriptDesc script;
	return EGFLoadScriptDesc(scriptFileName, script) && EGFCompileModelScript(script, sourcePath, outputFiles);
}

// the path of an output file in the game files or in outputDir
static ESearchPath scriptBatchOutputPath(const char* fileName, const char* outputDir, EqString& filePath)
{
	filePath = fileName;
	if (!outputDir)
		return SP_MOD;

	filePath = fnmPathCombine(outputDir, fileName);
	fnmPathFixSeparators(filePath);
	return SP_DIRECT;
}

// a model compiled without physics objects or skins has no .pod or .skin: the files of an earlier
// compile are removed (with source control)
static void scriptBatchRemoveUnusedOutputs(ArrayCRef<EGFScriptOutputFile> outputFiles, const char* outputDir)
{
	const EqStringRef optionalExts[] = { s_egfPhysicsObjectExt, s_egfSkinExt };

	// the model is the first output of a model script; the paths are compared with the same separators
	auto samePath = [](const char* pathA, const char* pathB) {
		EqString fixedA(pathA), fixedB(pathB);
		fnmPathFixSeparators(fixedA);
		fnmPathFixSeparators(fixedB);
		return !fixedA.CompareCaseIns(fixedB);
	};

	const EqString modelFileName = outputFiles[0].fileName;
	for (const EqStringRef ext : optionalExts)
	{
		const EqString fileName(fnmPathApplyExt(modelFileName, ext));
		if (arrayFindIndexF(outputFiles, [&](const EGFScriptOutputFile& outputFile) { return samePath(outputFile.fileName, fileName); }) != -1)
			continue;

		EqString filePath;
		const ESearchPath searchPath = scriptBatchOutputPath(fileName, outputDir, filePath);
		if (!g_fileSystem->FileExist(filePath, searchPath))
			continue;

		MsgWarning("Removing '%s', the script doesn't write it\n", filePath.ToCString());
		if (!g_fileSystem->FileRemove(filePath, searchPath))
			MsgError("Can't remove '%s'\n", filePath.ToCString());
	}
}

bool EGFWriteScriptFiles(ArrayCRef<EGFScriptOutputFile> outputFiles, const char* outputDir)
{
	bool result = true;
	for (const EGFScriptOutputFile& outputFile : outputFiles)
	{
		EqString filePath;
		const ESearchPath searchPath = scriptBatchOutputPath(outputFile.fileName, outputDir, filePath);

		g_fileSystem->MakeDir(fnmPathStripName(filePath), searchPath);
		IFileStreamPtr file = g_fileSystem->Open(filePath, FS_OPEN_WRITE, searchPath);
		if (!file)
		{
			MsgError("Failed to create file '%s' for writing\n", filePath.ToCString());
			result = false;
			continue;
		}

		MsgWarning("Writing '%s'\n", filePath.ToCString());
		outputFile.data->WriteToStream(file);
	}
	return result;
}

bool EGFCompileScript(const char* scriptFileName, const char* outputDir)
{
	Array<EGFScriptOutputFile> outputFiles(PP_SL);
	if (!EGFCompileScriptFiles(scriptFileName, outputFiles) || !EGFWriteScriptFiles(outputFiles, outputDir))
		return false;

	if (!scriptBatchIsMotionScript(scriptFileName))
		scriptBatchRemoveUnusedOutputs(outputFiles, outputDir);
	return true;
}

static void scriptBatchCollectDir(const EqString& dirPath, EqStringRef ext, Array<EqString>& scripts)
{
	CFileSystemFind fsFind(fnmPathCombine(dirPath, "*"), SP_ROOT);
	while (fsFind.Next())
	{
		const EqStringRef name = fsFind.GetPath();
		if (name[0] == '.')
			continue;

		const EqString path = fnmPathCombine(dirPath, name);
		if (fsFind.IsDirectory())
			scriptBatchCollectDir(path, ext, scripts);
		else if (!fnmPathExtractExt(name).CompareCaseIns(ext))
			scripts.append(path);
	}
}

void EGFCollectScriptBatch(const char* ext, Array<EqString>& scripts)
{
	if (!ext)
	{
		EGFCollectScriptBatch("asc", scripts);
		EGFCollectScriptBatch("esc", scripts);
		return;
	}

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
			scriptBatchCollectDir(arg, ext, scripts);
	}
}

int EGFCompileScriptBatch(ArrayCRef<EqString> scripts)
{
	const int outputDirArg = g_cmdLine->Find("-outputDir");
	const char* outputDir = nullptr;
	if (outputDirArg != -1)
		g_cmdLine->GetArgumentsOf(outputDirArg, &outputDir, 1);

	return EGFCompileScripts(scripts, outputDir);
}

int EGFCompileScripts(ArrayCRef<EqString> scripts, const char* outputDir)
{
	SourceControlScope scScope("+auto $APP_NAME$");

	// base scripts write nothing and are not compiled; a script that can't be loaded is compiled to report it
	Array<EqString> outputFiles(PP_SL);
	Array<EqString> compileScripts(PP_SL);
	for (const EqString& scriptFileName : scripts)
	{
		const int numOutputs = outputFiles.numElem();
		if (EGFScriptOutputs(scriptFileName, outputFiles) && outputFiles.numElem() == numOutputs)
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
		if (!EGFCompileScript(scriptFileName, outputDir))
			failed.append(scriptFileName);
	}

	if (compileScripts.numElem() > 1)
		MsgInfo("\n*** Compiled %d of %d scripts\n", compileScripts.numElem() - failed.numElem(), compileScripts.numElem());

	for (const EqString& scriptFileName : failed)
		MsgError("FAILED: %s\n", scriptFileName.ToCString());

	return failed.numElem();
}
