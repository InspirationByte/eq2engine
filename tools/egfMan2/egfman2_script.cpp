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

	// the bases, then the script over them
	const int baseCount = scriptChain.sections.numElem() - 1;
	const KVSection& scriptSection = *scriptChain.sections.back();
	if (IsMotion())
	{
		for (int i = 0; i < baseCount; ++i)
			KeyValues::ParseDesc(baseMotion, *scriptChain.sections[i]);
		static_cast<MotionScriptDesc&>(motion) = baseMotion;
		KeyValues::ParseDesc(motion, scriptSection);
	}
	else
	{
		for (int i = 0; i < baseCount; ++i)
			KeyValues::ParseDesc(baseModel, *scriptChain.sections[i]);
		static_cast<ModelScriptDesc&>(model) = baseModel;
		KeyValues::ParseDesc(model, scriptSection);
	}

	return true;
}

void EGFManScript::Write(KVSection& section) const
{
	if (chain.numElem() > 1)
		section.CreateSection("base", EqString(fnmPathExtractName(chain[chain.numElem() - 2])));

	if (IsMotion())
		KeyValues::WriteDesc<MotionScriptDesc>(motion, section, baseMotion);
	else
		KeyValues::WriteDesc<ModelScriptDesc>(model, section, baseModel);
}

bool EGFManScript::Save()
{
	KVSection section;
	Write(section);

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

bool EGFManScript::DrawUI()
{
	if (IsMotion())
	{
		const bool changed = motion.DrawUI();
		modified |= changed;
		return changed;
	}

	const EGFManScriptRefs refs{ baseModel, EqString(fnmPathCombine(fnmPathStripName(fileName), model.sourcePath)), sources };
	const bool changed = model.DrawUI(refs);
	modified |= changed;
	return changed;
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
	baseModel = ModelScriptDesc{};
	baseMotion = MotionScriptDesc{};
	sources.Clear();
	modified = false;
}
