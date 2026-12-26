//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: KeyValues desc of the bound types in Lua
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "utils/KeyValues.h"
#include "esl_luaref.h"

namespace esl
{
// array of the described fields, see scripting_esl_overview.md
LuaTable KVDescGetFields(const ScriptState& state, ArrayCRef<KVDescFieldInfo> fields);

namespace kvdesc
{
template<typename T>
void ParseDesc(T& descData, const KVSection& section) { KeyValues::ParseDesc(descData, section); }

template<typename T>
void WriteDesc(const T& descData, KVSection& section) { KeyValues::WriteDesc(descData, section); }

template<typename T>
void WriteDescDiff(const T& descData, KVSection& section, const T& baseData) { KeyValues::WriteDesc(descData, section, baseData); }

template<typename T>
LuaTable GetDescFields(const ScriptState& state) { return KVDescGetFields(state, T::Desc::GetFields()); }
}
}

// Members of a bound type with DEFINE_KEYVALUES_DESC. KVSection must be bound too
//		object:ParseDesc(section), object:WriteDesc(section), object:WriteDescDiff(section, baseObject)
//		Class.GetDescFields()
#define EQSCRIPT_BIND_KVDESC() \
	EQSCRIPT_BIND_STATIC_FUNC("ParseDesc", esl::kvdesc::ParseDesc<BindClass>) \
	EQSCRIPT_BIND_STATIC_FUNC("WriteDesc", esl::kvdesc::WriteDesc<BindClass>) \
	EQSCRIPT_BIND_STATIC_FUNC("WriteDescDiff", esl::kvdesc::WriteDescDiff<BindClass>) \
	EQSCRIPT_BIND_STATIC_FUNC("GetDescFields", esl::kvdesc::GetDescFields<BindClass>)
