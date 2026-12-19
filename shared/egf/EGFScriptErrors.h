//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: egfCa and animCa script compile errors with their place in the script
//////////////////////////////////////////////////////////////////////////////////

#pragma once

// A compile error or warning of a script description and its place: the script key of the value or
// of the list element ("modelfilename", "bodygroup", "sequence"), the id of the element (its name;
// the index of an element of a list without ids, "lod" 0, 1, ...) and the key of the element field
// ("model" of a bodygroup). An empty key: the error has no place in the script.
struct EGFScriptError
{
	EqString	key;
	EqString	element;
	EqString	field;
	EqString	message;
	bool		warning{ false };
};

// Collects the errors of the compiles on this thread while it exists (an editor shows them at their
// fields); the compilers write the messages to the console as before. Scopes may be nested, the
// innermost collects.
class EGFScriptErrorScope
{
public:
	EGFScriptErrorScope(Array<EGFScriptError>& errors);
	~EGFScriptErrorScope();

private:
	Array<EGFScriptError>&	m_errors;
	EGFScriptErrorScope*	m_prev{ nullptr };
};

// The place of the errors reported without a key by the code under it that does not know the
// element (a source model loaded for a model ref, an ESA file loaded for an animation).
class EGFScriptErrorPlace
{
public:
	EGFScriptErrorPlace(const char* key, const char* element, const char* field = nullptr);
	~EGFScriptErrorPlace();

	const char*				key;
	const char*				element;
	const char*				field;

private:
	EGFScriptErrorPlace*	m_prev{ nullptr };
};

// MsgError / MsgWarning of the message, and the error with its place for the collecting scope;
// a nullptr key takes the innermost EGFScriptErrorPlace (none: the error has no place)
void EGFScriptErrorMsg(const char* key, const char* element, const char* field, const char* fmt, ...) ATTRIB_FORMAT_PRINTF(4, 5);
void EGFScriptWarningMsg(const char* key, const char* element, const char* field, const char* fmt, ...) ATTRIB_FORMAT_PRINTF(4, 5);
