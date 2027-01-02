//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: egfCa and animCa script compile errors with their place in the script
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "EGFScriptErrors.h"

static thread_local EGFScriptErrorScope* s_errorScope = nullptr;
static thread_local Array<EGFScriptError>* s_errorList = nullptr;
static thread_local EGFScriptErrorPlace* s_errorPlace = nullptr;

EGFScriptErrorPlace::EGFScriptErrorPlace(const char* key, const char* element, const char* field)
	: key(key), element(element), field(field), m_prev(s_errorPlace)
{
	s_errorPlace = this;
}

EGFScriptErrorPlace::~EGFScriptErrorPlace()
{
	s_errorPlace = m_prev;
}

EGFScriptErrorScope::EGFScriptErrorScope(Array<EGFScriptError>& errors)
	: m_errors(errors), m_prev(s_errorScope)
{
	s_errorScope = this;
	s_errorList = &m_errors;
}

EGFScriptErrorScope::~EGFScriptErrorScope()
{
	s_errorScope = m_prev;
	s_errorList = m_prev ? &m_prev->m_errors : nullptr;
}

static void scriptErrorMsgV(bool warning, const char* key, const char* element, const char* field, const char* fmt, va_list args)
{
	EqString message = EqString::FormatV(fmt, args);

	// the console line ends with a new line, the collected message does not
	while (message.Length() && (message[message.Length() - 1] == '\n' || message[message.Length() - 1] == '\r'))
		message = message.Left(message.Length() - 1);

	LogMsg(warning ? SPEW_WARNING : SPEW_ERROR, "%s\n", message.ToCString());

	if (!s_errorList)
		return;

	if (!key && s_errorPlace)
	{
		key = s_errorPlace->key;
		element = s_errorPlace->element;
		field = s_errorPlace->field;
	}

	EGFScriptError error;
	error.key = key;
	error.element = element;
	error.field = field;
	error.message = std::move(message);
	error.warning = warning;

	// an error of every bone or frame is collected once
	const bool collected = arrayFindIndexF(*s_errorList, [&](const EGFScriptError& other) {
		return other.warning == error.warning && other.message == error.message && other.key == error.key
			&& other.element == error.element && other.field == error.field;
	}) != -1;
	if (!collected)
		s_errorList->append(std::move(error));
}

void EGFScriptErrorMsg(const char* key, const char* element, const char* field, const char* fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	scriptErrorMsgV(false, key, element, field, fmt, args);
	va_end(args);
}

void EGFScriptWarningMsg(const char* key, const char* element, const char* field, const char* fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	scriptErrorMsgV(true, key, element, field, fmt, args);
	va_end(args);
}
