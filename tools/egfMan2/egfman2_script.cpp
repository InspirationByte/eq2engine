//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - the open script: a model or motion script with its base scripts
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "egf/ScriptBatch.h"
#include "egfman2_script.h"

bool EGFManScript::IsMotion() const
{
	return !fnmPathExtractExt(fileName).CompareCaseIns("asc");
}

bool EGFManScript::Load(const char* scriptFileName)
{
	EGFScriptChain scriptChain;
	if (!scriptChain.Load(scriptFileName))
		return false;

	// scriptFileName may be fileName of this script
	Close();
	chain = scriptChain.fileNames;
	fileName = chain.back();

	if (IsMotion())
		scriptChain.ParseDesc(motion);
	else
		scriptChain.ParseDesc(model);

	return true;
}

// the difference of the description from the description of its base scripts (none: from the defaults)
template<typename T>
static bool EGFManWriteScriptDesc(const T& desc, const char* baseFileName, KVSection& section)
{
	T baseDesc;
	if (baseFileName && !EGFLoadScriptDesc(baseFileName, baseDesc))
		return false;

	KeyValues::WriteDesc(desc, section, baseDesc);
	return true;
}

bool EGFManScript::Write(KVSection& section) const
{
	const char* baseFileName = nullptr;
	if (chain.numElem() > 1)
	{
		baseFileName = chain[chain.numElem() - 2];
		section.CreateSection("base", EqString(fnmPathExtractName(baseFileName)));
	}

	return IsMotion() ? EGFManWriteScriptDesc(motion, baseFileName, section) : EGFManWriteScriptDesc(model, baseFileName, section);
}

bool EGFManScript::Save()
{
	KVSection section;
	if (!Write(section))
		return false;

	IFileStreamPtr file = g_fileSystem->Open(fileName, FS_OPEN_WRITE, SP_ROOT);
	if (!file)
	{
		MsgError("Can't write %s\n", fileName.ToCString());
		return false;
	}

	KeyValues::WriteText(file, section);
	modified = false;
	MsgInfo("Saved %s\n", fileName.ToCString());
	return true;
}

bool EGFManScript::Compile(Array<EGFScriptOutputFile>& outputFiles) const
{
	const EqString sourcePath = fnmPathStripName(fileName);
	if (IsMotion())
		return EGFCompileMotionScript(motion, sourcePath, outputFiles);

	return EGFCompileModelScript(model, sourcePath, outputFiles);
}

void EGFManScript::DrawUI()
{
	if (IsMotion() ? motion.DrawUI() : model.DrawUI())
		modified = true;
}

void EGFManScript::GetOutputs(Array<EqString>& outputFiles) const
{
	if (IsMotion())
		EGFMotionScriptOutputs(motion, outputFiles);
	else
		EGFModelScriptOutputs(model, outputFiles);
}

void EGFManScript::Close()
{
	fileName.Clear();
	chain.clear();
	model = EGFManModelScript{};
	motion = EGFManMotionScript{};
	modified = false;
}
