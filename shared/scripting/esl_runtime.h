#pragma once

#include "esl.h"

namespace esl::runtime
{
struct BaseClassInfo;

// Push pull is essential when you want to send or get values from Lua
template<typename T>
struct PushGet
{
	using PushFunc = void(*)(lua_State* L, const BaseType<T>& obj, int flags);
	using GetFunc = BaseType<T>* (*)(lua_State* L, int index, bool toCpp, bool& isConst, const BaseClassInfo& upcastBaseInfo);
	using GetThisFunc = ThisGetterFunc;

	static PushFunc Push;
	static GetFunc Get;
	static ThisGetterFunc GetThis;
};

// checks the class of the userdata, outOffset is the offset of the pointer to the base class
bool	CheckUserdataCanBeUpcasted(lua_State* L, int index, const char* typeName, intptr_t* outOffset = nullptr);

// number at the index as integer without the fraction, false if it is out of range
bool	ToInteger(lua_State* L, int index, lua_Integer& value);

// called by __gc: destroys the object now, or later in DestroyCollectedObjects while the destruction is deferred.
// The deferred objects belong to the state, closing it destroys them too
void	DestroyCollectedObject(lua_State* L, void* objPtr, void (*destroyFunc)(void* objPtr));
void	DestroyCollectedObjects(lua_State* L);
void	SetDeferObjectDestroy(lua_State* L, bool enable);

void	Init(lua_State* L);
BoxUD*	AllocBoxUD(lua_State* L, void* objPtr, int flags, const char* metaType);

}