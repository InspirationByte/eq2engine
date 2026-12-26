//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: KeyValues desc of the bound types in Lua
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "utils/KeyValues.h"
#include "esl.h"
#include "esl_luaref.h"
#include "esl_bind.h"
#include "esl_kvdesc.h"

static const char* eslKVDescGetTypeName(const KVDescFieldType& type)
{
	switch (type.kind)
	{
	case KVDESC_VALUES:
		switch (type.valueType)
		{
		case KVPAIR_INT:	return "int";
		case KVPAIR_FLOAT:	return "float";
		case KVPAIR_BOOL:	return "bool";
		default:			return "string";
		}
	case KVDESC_FLAGS:		return "flags";
	case KVDESC_ENUM:		return "enum";
	case KVDESC_SECTION:	return "section";
	default:				return "custom";
	}
}

esl::LuaTable esl::KVDescGetFields(const ScriptState& state, ArrayCRef<KVDescFieldInfo> fields)
{
	LuaTable result = state.CreateTable();
	int fieldIdx = 0;
	for (const KVDescFieldInfo& info : fields)
	{
		const KVDescFieldType& type = info.type;

		LuaTable field = state.CreateTable();
		field.Set("name", info.name.ToCString());
		field.Set("type", eslKVDescGetTypeName(type));
		field.Set("isArray", type.isArray);
		field.Set("isRepeated", type.isRepeated);
		field.Set("isReadOnly", info.writeFunc == nullptr);

		if (type.kind == KVDESC_VALUES)
			field.Set("count", type.valueCount);
		if (type.valueIndex != -1)
			field.Set("valueIndex", type.valueIndex);

		if (type.getNames)
		{
			LuaTable values = state.CreateTable();
			int valueIdx = 0;
			for (const KVDescFlagInfo& flagInfo : type.getNames())
			{
				LuaTable value = state.CreateTable();
				value.Set("name", flagInfo.name.ToCString());
				value.Set("value", flagInfo.value);
				values.Set(++valueIdx, value);
			}
			field.Set("values", values);
		}
		if (type.getFields)
			field.Set("fields", KVDescGetFields(state, type.getFields()));

		result.Set(++fieldIdx, field);
	}
	return result;
}
