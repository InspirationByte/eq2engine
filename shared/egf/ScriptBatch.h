//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: command line batch of the egfCa and animCa scripts
//////////////////////////////////////////////////////////////////////////////////

#pragma once

struct KVSection;

// adds the game paths of the files the script writes, for source control
using EGFScriptOutputsFunc = void (*)(const KVSection& script, Array<EqString>& outputFiles);

// compiles one script, outputDir (or nullptr) replaces the game directory as the output root
using EGFScriptCompileFunc = bool (*)(const char* scriptFileName, const char* outputDir);

// Compiles the scripts named on the command line: files with the extension, and the files with the
// extension in named directories and their subdirectories (a directory right after an option is
// the option value). A failed script does not stop the batch. With source control the batch is one
// changelist: the outputs of all scripts are prepared by one fstat and edit, new files added and
// unchanged ones reverted when it ends. -outputDir <dir> writes outside the game directory, without
// source control. Returns the number of failed scripts.
int EGFCompileScriptBatch(const char* ext, EGFScriptOutputsFunc getOutputs, EGFScriptCompileFunc compile);
