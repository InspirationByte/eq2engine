//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - the open script: a model or motion script with its base scripts
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "egf/EGFGenerator.h"
#include "egf/MotionPackageGenerator.h"
#include "egf/ScriptBatch.h"

// a model (.esc) or motion (.asc) script with its base scripts, parsed into the description the
// compiler uses
struct EGFManScript
{
	// loads the script and its bases, false keeps nothing
	bool				Load(const char* scriptFileName);
	void				Close();

	// the base key and the difference of the description from its base scripts; false if a base
	// can't be loaded
	bool				Write(KVSection& section) const;

	// rewrites the script file whole (comments and the key order are lost)
	bool				Save() const;

	// compiles the description into memory
	bool				Compile(Array<EGFScriptOutputFile>& outputFiles) const;

	// the model of a model script, the model a motion script is made for
	const EqString&		GetModelFileName() const { return IsMotion() ? motion.model : model.modelFileName; }

	bool				IsOpen() const { return fileName.Length() > 0; }
	bool				IsMotion() const;

	// a script without outputs is a base script, it is compiled only through the scripts based on it
	bool				IsBase() const { return outputs.isEmpty(); }

	EqString			fileName;
	Array<EqString>		chain{ PP_SL };		// root base first, the script last
	Array<EqString>		outputs{ PP_SL };	// game paths of the written files
	ModelScriptDesc		model;				// .esc
	MotionScriptDesc	motion;				// .asc
};
