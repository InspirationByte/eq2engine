//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: egfCa and animCa script files: base scripts, compiling, command line batch
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "utils/KeyValues.h"

// A script file with its base scripts: the key "base <file>" names a script in the same directory whose
// description the script overrides (KVDesc overlay, see keyvalues.md), the base can have its own base.
struct EGFScriptChain
{
	~EGFScriptChain();

	// loads the script and its bases; fails on a missing file, a base in another directory or a cycle
	bool			Load(const char* scriptFileName);

	// parses the chain from the root base to the script over desc
	template<typename T>
	void			ParseDesc(T& desc) const;

	Array<EqString>		fileNames{ PP_SL };		// root base first, the script last
	Array<KVSection*>	sections{ PP_SL };
};

template<typename T>
inline void EGFScriptChain::ParseDesc(T& desc) const
{
	for (const KVSection* section : sections)
		KeyValues::ParseDesc(desc, *section);
}

// loads the script with its bases and parses them into desc
template<typename T>
inline bool EGFLoadScriptDesc(const char* scriptFileName, T& desc)
{
	EGFScriptChain chain;
	if (!chain.Load(scriptFileName))
		return false;

	chain.ParseDesc(desc);
	return true;
}

// Model scripts (.esc, egfCa) and motion scripts (.asc, animCa) are told apart by the extension.

// adds the game paths of the files the script writes, returns false if the script can't be loaded;
// a loaded script that writes nothing is a base script
bool EGFScriptOutputs(const char* scriptFileName, Array<EqString>& outputFiles);

// compiles one script, outputDir (or nullptr) replaces the game directory as the output root
bool EGFCompileScript(const char* scriptFileName, const char* outputDir);

// Compiles the scripts in the given order. Base scripts (no outputs) are skipped. A failed script
// does not stop the batch. With source control the batch is one changelist: the outputs of all
// scripts are prepared by one fstat and edit, new files added and unchanged ones reverted when it
// ends. outputDir (or nullptr) writes outside the game directory, without source control.
// Returns the number of failed scripts.
int EGFCompileScripts(ArrayCRef<EqString> scripts, const char* outputDir);

// Collects the scripts named on the command line: files with the extension, and the files with the
// extension in named directories and their subdirectories (a directory right after an option is
// the option value). Without ext collects the motion scripts, then the model scripts.
void EGFCollectScriptBatch(const char* ext, Array<EqString>& scripts);

// compiles the collected scripts with EGFCompileScripts, -outputDir <dir> is the output directory
int EGFCompileScriptBatch(ArrayCRef<EqString> scripts);
