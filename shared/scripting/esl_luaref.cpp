#include <lua.hpp>
#include "core/core_common.h"

#include "esl.h"
#include "esl_luaref.h"


namespace esl
{
LuaRawRef::~LuaRawRef()
{
	Unref();
}

LuaRawRef::LuaRawRef(lua_State* L) 
	: m_state(L)
{
}

LuaRawRef::LuaRawRef(lua_State* L, int idx, int type)
	: m_state(L)
{
	ESL_ACCESS();
	if (lua_gettop(L) == 0)
		return;
	const int itmType = lua_type(L, idx);
	if(type == itmType)
	{
		lua_pushvalue(L, idx);
		m_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	}
}

LuaRawRef::LuaRawRef(const LuaRawRef& other)
	: m_state(other.m_state)
{
	if (!other.IsValid())
		return;
	ESL_ACCESS();
	other.Push();
	m_ref = luaL_ref(m_state, LUA_REGISTRYINDEX);
}

LuaRawRef::LuaRawRef(LuaRawRef&& other) noexcept
	: m_state(other.m_state), m_ref(other.m_ref)
{
	other.m_state = nullptr;
	other.m_ref = LUA_NOREF;
}

LuaRawRef& LuaRawRef::operator=(const LuaRawRef& other)
{
	if (&other == this)
		return *this;

	Unref();
	m_state = other.m_state;
	if (!other.IsValid())
		return *this;

	ESL_ACCESS();
	other.Push();
	m_ref = luaL_ref(m_state, LUA_REGISTRYINDEX);
	return *this;
}

LuaRawRef& LuaRawRef::operator=(LuaRawRef&& other) noexcept
{
	if (&other == this)
		return *this;

	Unref();
	m_state = other.m_state;
	m_ref = other.m_ref;

	other.m_state = nullptr;
	other.m_ref = LUA_NOREF;

	return *this;
}

LuaRawRef& LuaRawRef::operator=(std::nullptr_t)
{
	Unref();
	return *this;
}

bool LuaRawRef::operator==(LuaRawRef const& rhs) const
{
	if (!IsValid() || !rhs.IsValid())
		return IsValid() == rhs.IsValid();
	
	if (m_state == rhs.m_state)
	{
		ESL_ACCESS();
		lua_rawgeti(m_state, LUA_REGISTRYINDEX, m_ref);
		lua_rawgeti(m_state, LUA_REGISTRYINDEX, rhs.m_ref);
		const bool result = lua_rawequal(m_state, -1, -2);
		lua_pop(m_state, 2);

		return result;
	}

	return false;
}

void LuaRawRef::Release()
{
	Unref();
}

// Pushes the referenced Lua value onto the stack
void LuaRawRef::Push() const
{
	ASSERT_MSG(IsValid(), "Lua ref is not valid, consider addinh IsValid check");
	ESL_ACCESS();
	lua_rawgeti(m_state, LUA_REGISTRYINDEX, m_ref);
}

bool LuaRawRef::IsValid() const
{
	return m_state && m_ref != LUA_NOREF;
}

void LuaRawRef::Unref()
{
	if (!IsValid())
		return;
	ESL_ACCESS();
	luaL_unref(m_state, LUA_REGISTRYINDEX, m_ref);
	m_ref = LUA_NOREF;
}

int LuaTable::Length() const
{
	if (!IsValid())
		return 0;

	esl::runtime::StackGuard g(m_state);
	Push();
	lua_len(m_state, -1);
	const int len = lua_tointeger(m_state, -1);
	return len;
}

LuaTable::IPairsIterator::IPairsIterator(const esl::LuaTable& table)
{
	if (!table.IsValid())
		return;

	ESL_ACCESS();
	L = table.GetState();
	lua_checkstack(L, 2);
	table.Push();

	tableIndex = lua_gettop(L);
	arrayIndex = 1;
	lua_rawgeti(L, tableIndex, arrayIndex);
}

LuaTable::IPairsIterator::~IPairsIterator()
{
	if (L == nullptr)
		return;

	lua_settop(L, tableIndex - 1);
}

LuaTable::IPairsIterator& LuaTable::IPairsIterator::operator++()
{
	ESL_ACCESS();
	lua_settop(L, tableIndex);
	lua_rawgeti(L, tableIndex, ++arrayIndex);
	return *this;
}

bool LuaTable::IPairsIterator::AtEnd() const
{
	return L == nullptr || lua_type(L, -1) == LUA_TNIL; 
}

int	LuaTable::IPairsIterator::operator*() const
{
	return arrayIndex;
}

}
