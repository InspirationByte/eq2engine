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
#include "egfman2_sources.h"

// what the reference lists of the model script editors are made of
struct EGFManScriptRefs
{
	const ModelScriptDesc&	base;		// the description of the base scripts
	EqString				refsDir;	// the source files directory: the script directory with source_path
	EGFManSourceCache&		sources;
};

// The descriptions with their editing UI: parsing and writing stay in the base descriptions, the
// derived ones add the helpers and the drawing. DrawUI returns true when a value is changed.
// A derived script can't remove what its base scripts add (see KeyValues WriteDesc), so the UI
// takes the description of the base scripts and keeps the inherited elements. The names a field
// references (models, FBX models, shape keys, bones, materials) are listed from the script and
// its source models.
struct EGFManModelScript : ModelScriptDesc
{
	bool				DrawUI(const EGFManScriptRefs& refs);
};

struct EGFManMotionScript : MotionScriptDesc
{
	bool				DrawUI();
};

// a model (.esc) or motion (.asc) script with its base scripts, parsed into the description the
// compiler uses; the description is edited in memory until it is saved
struct EGFManScript
{
	// loads the script and its bases, false keeps nothing
	bool				Load(const char* scriptFileName);
	void				Close();

	// the base key and the difference of the description from its base scripts as they were loaded
	void				Write(KVSection& section) const;

	// rewrites the script file whole (comments and the key order are lost)
	bool				Save();

	// compiles the description into memory
	bool				Compile(Array<EGFScriptOutputFile>& outputFiles) const;

	// draws the editors of the description, sets modified; true when a value is changed
	bool				DrawUI();

	// game paths of the files the description writes
	void				GetOutputs(Array<EqString>& outputFiles) const;

	// the model of a model script, the model a motion script is made for
	const EqString&		GetModelFileName() const { return IsMotion() ? motion.model : model.modelFileName; }

	bool				IsOpen() const { return fileName.Length() > 0; }
	bool				IsMotion() const;

	// a script without outputs is a base script, it is compiled only through the scripts based on it
	bool				IsBase() const { return GetMainOutput().Length() == 0; }

	EqString			fileName;
	Array<EqString>		chain{ PP_SL };		// root base first, the script last
	EGFManModelScript	model;				// .esc
	EGFManMotionScript	motion;				// .asc
	ModelScriptDesc		baseModel;			// the base scripts parsed, the description is written as the difference from it
	MotionScriptDesc	baseMotion;
	EGFManSourceCache	sources;			// the source models of the reference lists
	bool				modified{ false };	// the description differs from the saved file

private:
	const EqString&		GetMainOutput() const { return IsMotion() ? motion.package : model.modelFileName; }
};
