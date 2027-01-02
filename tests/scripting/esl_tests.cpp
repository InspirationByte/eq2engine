//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2021
//////////////////////////////////////////////////////////////////////////////////
// Description: Lua object
//////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#include "core/core_common.h"
#include "utils/KeyValues.h"

#include "scripting/esl.h"
#include "scripting/esl_luaref.h"
#include "scripting/esl_bind.h"
#include "scripting/esl_event.h"
#include "scripting/esl_kvdesc.h"

class LuaStateTest
{
public:
	LuaStateTest();
	~LuaStateTest();

	operator lua_State* () { return m_instance; }

private:

	lua_State* m_instance;
};

//---------------------------------------------------

enum ETestUntyped
{
	TEST_ENUM_1,
	TEST_ENUM_2,
	TEST_ENUM_3
};

enum ETestTyped : int
{
	TEST_TYPED_ENUM_1,
	TEST_TYPED_ENUM_2,
	TEST_TYPED_ENUM_3
};

struct Spline
{
	virtual ~Spline() = default;
	Spline() = default;
	Spline(int value)
	{
		nonDefaultConstructor = true;
	}

	virtual void Load(const KVSection* section)
	{
		loadBaseCalled = true;		
	}
	virtual void Save(KVSection* section)
	{
		saveBaseCalled = true;
	}

	int NonVirtualFunc(esl::ScriptState state, int valueA, int valueB, int valueC)
	{
		nonVirtualCalled = true;
		return valueB;
	}

	void SetFlags(int16 newFlags)
	{
		Msg("Setter SetFlags\n");
		flags = newFlags;
	}

	int16 GetFlags() const
	{
		Msg("Getter GetFlags\n");
		return flags;
	}

	EqString		name;
	maVec3		position;
	ETestTyped		angle;
	ETestUntyped	length;
	int				vehicleZoneNameHash{ 0 };
	float			speedLimit{ 50.0f };
	int16			numLanes{ 0 };
	int16			laneDirs{ 0 };
	int16			laneDisabled{ 0 };
	int16			flags{ 0 };

	bool loadBaseCalled = false;
	bool saveBaseCalled = false;
	bool nonVirtualCalled = false;
	bool nonDefaultConstructor = false;
};


// Inheritance test only
struct TerrainSpline : public Spline
{
	TerrainSpline() = default;
	TerrainSpline(int value, const char* message, Spline& other)
	{
		other.Save(nullptr);
		//MsgWarning("TerrainSpline::Ctor variant called, arg %d, %s, other name: %s\n", value, message, other.name.ToCString());
		name = message;
		vehicleZoneNameHash = value;
	}

	maVec2 GetPoint(const esl::ScriptState& scriptState, int index, const maVec2& from, const EqString& str)
	{ 
		ASSERT(str.Length() > 0);
		//MsgWarning("TerrainSpline::GetPoint called, arg %d, vehicleZoneNameHash = %d, from = %.2f, %.2f, %s\n", index, vehicleZoneNameHash, from.x, from.y, str.ToCString());
		return position.xz();// points[index];
	}

	void Load(const KVSection* section) override
	{
		loadOverrideCalled = true;
	}

	void Save(KVSection* section) override
	{
		saveOverrideCalled = true;
	}

	void Save(KVSection* section, bool useTest)
	{
		// ToCpp gives us this opportunity
		if(section)
		{
			delete section;
		}

		saveOverloadCalled = true;
	}

	Array<maVec3> points{ PP_SL };

	bool loadOverrideCalled = false;
	bool saveOverrideCalled = false;
	bool saveOverloadCalled = false;
};

template<typename T, esl::binder::EOpType OpType>
int VectorOperatorsFunc(lua_State* L)
{
	esl::ScriptState state(L);
	
	constexpr int opIdxA = 1;
	constexpr int opIdxB = 2;

	bool isConst;
	if constexpr (OpType == esl::binder::OP_unm)
	{
		// NOTE: not performing additional type checking
		esl::runtime::New<T>(state, -*esl::runtime::PushGet<T>::Get(state, opIdxA, false, isConst, {}));
		return 1;
	}
	else if constexpr (OpType == esl::binder::OP_not)
	{
		// NOTE: not performing additional type checking
		lua_pushboolean(state, !*esl::runtime::PushGet<T>::Get(state, opIdxA, false, isConst, {}));
		return 1;
	}
	else
	{
		T tmpLhs;
		T tmpRhs;
		const T* lhs = &tmpLhs;
		const T* rhs = &tmpRhs;
		const int lhsType = state.GetStackType(opIdxA);
		const int rhsType = state.GetStackType(opIdxB);

		if (lhsType == LUA_TNUMBER)
		{
			tmpLhs = lua_tonumber(state, opIdxA);
		}
		else
		{
			auto valResult = esl::runtime::GetValue<const T*, true, false>(state, opIdxA);
			if (!valResult) state.ThrowError(valResult.errorMessage);
			lhs = *valResult;
		}

		if(rhsType == LUA_TNUMBER)
		{
			tmpRhs = lua_tonumber(state, opIdxB);
		}
		else
		{
			auto valResult = esl::runtime::GetValue<const T*, true, false>(state, opIdxB);
			if (!valResult) state.ThrowError(valResult.errorMessage);
			rhs = *valResult;
		}

		if constexpr (OpType == esl::binder::OP_add)
			esl::runtime::New<T>(state, *lhs + *rhs);
		else if constexpr (OpType == esl::binder::OP_sub)
			esl::runtime::New<T>(state, *lhs - *rhs);
		else if constexpr (OpType == esl::binder::OP_mul)
			esl::runtime::New<T>(state, *lhs * *rhs);
		else if constexpr (OpType == esl::binder::OP_div)
			esl::runtime::New<T>(state, *lhs / *rhs);
		else if constexpr (OpType == esl::binder::OP_mod)
			esl::runtime::New<T>(state, *lhs % *rhs);
		else if constexpr (OpType == esl::binder::OP_band)
			esl::runtime::New<T>(state, *lhs & *rhs);
		else if constexpr (OpType == esl::binder::OP_bor)
			esl::runtime::New<T>(state, *lhs | *rhs);
		else if constexpr (OpType == esl::binder::OP_xor)
			esl::runtime::New<T>(state, *lhs ^ *rhs);
		else if constexpr (OpType == esl::binder::OP_shl)
			esl::runtime::New<T>(state, *lhs << *rhs);
		else if constexpr (OpType == esl::binder::OP_shr)
			esl::runtime::New<T>(state, *lhs >> *rhs);
		else if constexpr (OpType == esl::binder::OP_eq)
			lua_pushboolean(state, *lhs == *rhs);
		else if constexpr (OpType == esl::binder::OP_lt)
			lua_pushboolean(state, *lhs < *rhs);
		else if constexpr (OpType == esl::binder::OP_le)
			lua_pushboolean(state, *lhs <= *rhs);
		else
			static_assert(sizeof(T) > 0, "Unsupported operator type");
		return 1;
	}
}

#define BIND_VECTOR_OPERATORS() \
	EQSCRIPT_BIND_OP_CUSTOM(VectorOperatorsFunc, eq)  \
	EQSCRIPT_BIND_OP_CUSTOM(VectorOperatorsFunc, lt)  \
	EQSCRIPT_BIND_OP_CUSTOM(VectorOperatorsFunc, le)  \
	EQSCRIPT_BIND_OP_CUSTOM(VectorOperatorsFunc, unm) \
	EQSCRIPT_BIND_OP_CUSTOM(VectorOperatorsFunc, add) \
	EQSCRIPT_BIND_OP_CUSTOM(VectorOperatorsFunc, sub) \
	EQSCRIPT_BIND_OP_CUSTOM(VectorOperatorsFunc, mul) \
	EQSCRIPT_BIND_OP_CUSTOM(VectorOperatorsFunc, div)

EQSCRIPT_BIND_TYPE_NO_PARENT(maVec2, "Vector2D", esl::BY_VALUE)
EQSCRIPT_TYPE_BEGIN(maVec2)
	EQSCRIPT_BIND_CONSTRUCTOR(float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec2&)

	EQSCRIPT_BIND_VAR(x)
	EQSCRIPT_BIND_VAR(y)

	BIND_VECTOR_OPERATORS()
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_NO_PARENT(maVec3, "Vector3D", esl::BY_VALUE)
EQSCRIPT_TYPE_BEGIN(maVec3)
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR(float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec2&, float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, const maVec2&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&)

	EQSCRIPT_BIND_FUNC(xy)
	EQSCRIPT_BIND_FUNC(yz)
	EQSCRIPT_BIND_FUNC(xz)

	EQSCRIPT_BIND_VAR(x)
	EQSCRIPT_BIND_VAR(y)
	EQSCRIPT_BIND_VAR(z)

	BIND_VECTOR_OPERATORS()
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_NO_PARENT(maQuat, "Quaternion", esl::BY_VALUE)
EQSCRIPT_TYPE_BEGIN(maQuat)
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(float, float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, const maVec3&)
	
	EQSCRIPT_BIND_OP(unm)
	EQSCRIPT_BIND_OP(add)
	EQSCRIPT_BIND_OP(sub)
	EQSCRIPT_BIND_OP(mul)

	EQSCRIPT_BIND_VAR(x)
	EQSCRIPT_BIND_VAR(y)
	EQSCRIPT_BIND_VAR(z)
	EQSCRIPT_BIND_VAR(w)

	EQSCRIPT_BIND_FUNC(normalize)
	EQSCRIPT_BIND_FUNC(fastNormalize)

	EQSCRIPT_BIND_FUNC(isValid)
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_NO_PARENT(maTransform, "Transform3D", esl::BY_VALUE)
EQSCRIPT_TYPE_BEGIN(maTransform)
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, const maQuat&, const maVec3&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, const maVec3&, const maVec3&)

	EQSCRIPT_BIND_VAR(t)
	EQSCRIPT_BIND_VAR(r)
	EQSCRIPT_BIND_VAR(s)
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_NO_PARENT(KVSection, "KVSection", esl::BY_REF)
EQSCRIPT_TYPE_BEGIN(KVSection)
	EQSCRIPT_BIND_CONSTRUCTOR()
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_NO_PARENT(Spline, "Spline", esl::BY_REF)
EQSCRIPT_TYPE_BEGIN(Spline)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(int)
	EQSCRIPT_BIND_FUNC(Load)
	EQSCRIPT_BIND_FUNC(Save)
	EQSCRIPT_BIND_FUNC(NonVirtualFunc)
	EQSCRIPT_BIND_VAR(name)
	EQSCRIPT_BIND_VAR(position)
	EQSCRIPT_BIND_VAR(angle)
	EQSCRIPT_BIND_VAR(length)
	EQSCRIPT_BIND_VAR(vehicleZoneNameHash)
	EQSCRIPT_BIND_VAR(speedLimit)
	EQSCRIPT_BIND_VAR(numLanes)
	EQSCRIPT_BIND_VAR(laneDirs)
	EQSCRIPT_BIND_VAR(laneDisabled)

	EQSCRIPT_BIND_VAR_EX_GET_SET(flags, GetFlags, SetFlags)
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_WITH_PARENT(TerrainSpline, Spline, "TerrainSpline")
EQSCRIPT_TYPE_BEGIN(TerrainSpline)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(int, const char*, Spline&)
	EQSCRIPT_BIND_FUNC(GetPoint)
	EQSCRIPT_BIND_FUNC_OVERLOAD(Save, void, (KVSection*, bool), ESL_APPLY_TRAITS(void, esl::ToCpp<KVSection*)>, bool)
	EQSCRIPT_BIND_FUNC_NAMED_OVERLOAD("SaveStandard", Save, void, (KVSection*))
EQSCRIPT_TYPE_END

//-------------------------------------------------------

LuaStateTest::LuaStateTest()
{
	m_instance = luaL_newstate();
	luaL_openlibs(m_instance);

	// TODO: move this to esl::InitState()
	esl::ScriptState state(m_instance);
	esl::LuaEvent::Bind(state);

	state.RegisterClass<maVec2>();
	state.RegisterClass<maVec3>();
	state.RegisterClass<maQuat>();
	state.RegisterClass<maTransform>();
	state.RegisterClass<KVSection>();

	// setup stuff for tests
	state.RunChunk(R"(

function EXPECT_EQ(val, exp)
	if not (val == exp) then
		error("expected: " .. tostring(exp) .. ", got " .. tostring(val))
	end
end

function EXPECT_TRUE(val)
	if not val then
		error("expected: true, got " .. tostring(val))
	end
end

checkValueNumber = 555
checkValueString1 = "Hello from Universe"
checkValueString2 = "BaseClass check"

)");
}

LuaStateTest::~LuaStateTest()
{
	lua_gc(m_instance, LUA_GCCOLLECT, 0);
	lua_close(m_instance);
}

#define LUA_GTEST_CHUNK(expression) \
  GTEST_AMBIGUOUS_ELSE_BLOCKER_                                 \
  if (const ::testing::AssertionResult gtest_ar_ =              \
	::testing::AssertionResult(state.RunChunk(expression)));    \
  else                                                          \
	GTEST_FATAL_FAILURE_(expression) << esl::runtime::GetLastError(state)

#define LUA_GTEST_CHUNK_FAIL(expression) \
  GTEST_AMBIGUOUS_ELSE_BLOCKER_                                 \
  if (const ::testing::AssertionResult gtest_ar_ =              \
	::testing::AssertionResult(!state.RunChunk(expression)));    \
  else                                                          \
	GTEST_NONFATAL_FAILURE_(expression) << "Lua chunk succeeded when it should have been failed"

//-------------------------------------------------------

template<typename T>
static void PrintTypeInfo()
{
	static const char* typesStr[] = {
		"null",
		"const",
		"dtor",
		"ctor",
		"func",
		"c_func",
		"var",
		"operator",
	};

	esl::TypeInfo typeInfo = esl::ScriptClass<T>::GetTypeInfo();

	Msg("type %s%s%s\n", typeInfo.className, typeInfo.baseClassName ? " : " : "", typeInfo.baseClassName ? typeInfo.baseClassName : "");
	for (const esl::Member& mem : typeInfo.members)
	{
		if (mem.type == esl::MEMB_CTOR)
			Msg("   %s(%s)\n", mem.name, mem.signature);
		else if (mem.type == esl::MEMB_VAR)
			Msg("   %s %s : %s\n", typesStr[mem.type], mem.name, mem.signature);
		else if (mem.type == esl::MEMB_FUNC)
			Msg("   %s %s(%s) %s\n", typesStr[mem.type], mem.name, mem.signature, mem.isConst ? "const" : "");
		else
			Msg("   %s\n", mem.name);
	}
	Msg("end\n");
}

TEST(EQSCRIPT_TESTS, TestBinder)
{
	//PrintTypeInfo<Spline>();
	//PrintTypeInfo<TerrainSpline>();

	// TEST: validate binder
	{
		esl::TypeInfo typeInfo = esl::ScriptClass<Spline>::GetTypeInfo();

		EXPECT_NE(typeInfo.pushType, esl::BY_VALUE);

		EXPECT_EQ(typeInfo.members[0].type, esl::MEMB_DTOR) << "Destructor must be included and be first";

		// check constructors
		EXPECT_EQ(typeInfo.members[1].type, esl::MEMB_CTOR);
		EXPECT_EQ(typeInfo.members[2].type, esl::MEMB_CTOR);
		EXPECT_EQ(EqStringRef(typeInfo.members[2].signature), EqStringRef("number"));

		// check members
		EXPECT_EQ(typeInfo.members[3].type, esl::MEMB_FUNC);
		EXPECT_EQ(EqStringRef(typeInfo.members[3].signature), EqStringRef("KVSection"));

		// TEST: validate LuaTypeAlias
		EXPECT_EQ(typeInfo.members[6].type, esl::MEMB_VAR);
		EXPECT_EQ(EqStringRef(typeInfo.members[6].signature), EqStringRef("string"));

		// TEST: validate LuaTypeAlias
		EXPECT_EQ(typeInfo.members[7].type, esl::MEMB_VAR);
		EXPECT_EQ(EqStringRef(typeInfo.members[7].signature), EqStringRef("Vector3D"));

		// TEST: validate LuaTypeAlias enum type
		EXPECT_EQ(typeInfo.members[8].type, esl::MEMB_VAR);
		EXPECT_EQ(EqStringRef(typeInfo.members[8].signature), EqStringRef("number"));

		// TEST: validate LuaTypeAlias enum type
		EXPECT_EQ(typeInfo.members[9].type, esl::MEMB_VAR);
		EXPECT_EQ(EqStringRef(typeInfo.members[9].signature), EqStringRef("number"));
	}

	// TEST: validate binder with base class
	{
		esl::TypeInfo typeInfo = esl::ScriptClass<TerrainSpline>::GetTypeInfo();

		EXPECT_NE(typeInfo.pushType, esl::BY_VALUE);

		// TEST: base class matching
		EXPECT_EQ(typeInfo.baseGetter().className, typeInfo.baseClassName);

		// TEST: derived types must have their destructor too
		EXPECT_EQ(typeInfo.members[0].type, esl::MEMB_DTOR) << "Destructor must be included and be first";

		// check constructors
		EXPECT_EQ(typeInfo.members[1].type, esl::MEMB_CTOR);
		EXPECT_EQ(typeInfo.members[2].type, esl::MEMB_CTOR);
		EXPECT_EQ(EqStringRef(typeInfo.members[2].signature), EqStringRef("number,string,Spline"));
	}

	// TEST: validate binder byVal of type info
	{
		esl::TypeInfo typeInfo = esl::ScriptClass<maVec2>::GetTypeInfo();

		EXPECT_EQ(typeInfo.pushType, esl::BY_VALUE);
	}
}

TEST(EQSCRIPT_TESTS, TestInstantiation)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();
	state.RegisterClass<TerrainSpline>();

	// TEST: default constructor
	LUA_GTEST_CHUNK("spl = Spline.new()");
	{
		Spline& testResults = *state.GetGlobal<Spline&>("spl");
		EXPECT_FALSE(testResults.nonDefaultConstructor);
	}

	// TEST: additional constructor
	LUA_GTEST_CHUNK("spl = Spline.new(9999)");
	{
		Spline& testResults = *state.GetGlobal<Spline&>("spl");
		EXPECT_TRUE(testResults.nonDefaultConstructor);
	}

	// TEST: other object and upcasting brought to native code
	LUA_GTEST_CHUNK("spl = TerrainSpline.new()");
}

TEST(EQSCRIPT_TESTS, TestVariables)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();
	state.RegisterClass<TerrainSpline>();

	// TEST: default constructor
	LUA_GTEST_CHUNK("spl = Spline.new()");

	// TEST: other class with additional costructor
	LUA_GTEST_CHUNK("spl = TerrainSpline.new(333, checkValueString1, spl)");

	// TEST: constructor passing arguments to object
	LUA_GTEST_CHUNK("EXPECT_EQ(spl.name, checkValueString1)");
	LUA_GTEST_CHUNK("EXPECT_EQ(spl.vehicleZoneNameHash, 333)");
	{
		TerrainSpline* testResults = *state.GetGlobal<TerrainSpline*>("spl");
		EXPECT_EQ(testResults->vehicleZoneNameHash, 333);
	}

	// TEST: constructor call with upcasting argument: TerrainSpline to Spline
	LUA_GTEST_CHUNK("spl = TerrainSpline.new(1337, checkValueString2, spl)");
	{
		TerrainSpline& testResults = *state.GetGlobal<TerrainSpline&>("spl");
		EXPECT_FALSE(testResults.nonDefaultConstructor);
	}

	// TEST: constructor passing arguments to object
	LUA_GTEST_CHUNK("EXPECT_EQ(spl.name, checkValueString2)");
	LUA_GTEST_CHUNK("EXPECT_EQ(spl.vehicleZoneNameHash, 1337)");

	// TEST: property newindex (setter) and index (getter)
	LUA_GTEST_CHUNK("spl.vehicleZoneNameHash = checkValueNumber");
	LUA_GTEST_CHUNK("EXPECT_EQ(spl.vehicleZoneNameHash, checkValueNumber)");

	// TEST: custom property getter and setter
	LUA_GTEST_CHUNK("spl.flags = 12345");
	LUA_GTEST_CHUNK("EXPECT_EQ(spl.flags, 12345)");
}

struct NestedVariable
{
	NestedVariable()
	{
		nestedByRef.name = "name_must_change";
		nestedByRef.numLanes = 666;
		nestedByValue = 888.888;
	}

	// they both must behave equally inside Lua
	maVec2 nestedByValue;
	Spline nestedByRef;
};

EQSCRIPT_BIND_TYPE_NO_PARENT(NestedVariable, "NestedVariable", esl::BY_VALUE)
EQSCRIPT_TYPE_BEGIN(NestedVariable)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_VAR(nestedByValue)
	EQSCRIPT_BIND_VAR(nestedByRef)
EQSCRIPT_TYPE_END

TEST(EQSCRIPT_TESTS, TestNestedVariables)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();
	state.RegisterClass<NestedVariable>();

	LUA_GTEST_CHUNK("obj = NestedVariable.new()");

	// TODO: state.GetGlobal<esl::Object<T>>
	lua_getglobal(state, "obj");
	esl::Object<NestedVariable> obj = *esl::runtime::GetValue<esl::Object<NestedVariable>, true>(state, -1);

	NestedVariable& objRef = *obj;

	// BY_VALUE behaviour should not affect this assignment and work directly
	LUA_GTEST_CHUNK("obj.nestedByValue.x = 555.0");				// BY_VALUE_FLAG_COPY must not be used, activated by ByValueRef trait
	ASSERT_EQ(objRef.nestedByValue.x, 555.0);

	objRef.nestedByValue.x = 333.0;
	LUA_GTEST_CHUNK("EXPECT_EQ(obj.nestedByValue.x, 333.0)");	// passing this confirms that object has the same reference

	// check BY_REF just in case
	LUA_GTEST_CHUNK("obj.nestedByRef.numLanes = 555");
	ASSERT_EQ(objRef.nestedByRef.numLanes, 555);
}

TEST(EQSCRIPT_TESTS, TestAddingToMetatable)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();
	state.RegisterClass<TerrainSpline>();

	LUA_GTEST_CHUNK("spl = TerrainSpline.new()");

	// TEST: adding methods to metatable
	LUA_GTEST_CHUNK("TerrainSpline.Try = function(self, v) return v end; EXPECT_EQ(120, spl:Try(120))");
}

TEST(EQSCRIPT_TESTS, TestFunctionCalls)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();
	state.RegisterClass<TerrainSpline>();

	// TEST: default constructor
	LUA_GTEST_CHUNK("spl = TerrainSpline.new()");

	// TEST: function call with arguments
	LUA_GTEST_CHUNK("spl:GetPoint(1337, Vector2D.new(0, 68), \"Hello from Lua\")");

	// TEST: argument matching - should fail on nil
	LUA_GTEST_CHUNK_FAIL("spl:GetPoint(666, nil, \"From Russia with NIL\")");

	// TEST: argument matching - should fail on non-userdata
	LUA_GTEST_CHUNK_FAIL("spl:GetPoint(1900 / 2, 9999, \"Whoops\")");

	// TEST: argument matching - should fail on incorrect userdata
	LUA_GTEST_CHUNK_FAIL("spl:GetPoint(1900 / 2, spl, \"Whoops\")");

	// TEST: check arguments with function that has Lua State as first argument
	LUA_GTEST_CHUNK("EXPECT_EQ(spl:NonVirtualFunc(1555, 625, 525), 625)");
}

TEST(EQSCRIPT_TESTS, TestInheritClassFunctionCalls)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();
	state.RegisterClass<TerrainSpline>();

	// TEST: default constructor
	LUA_GTEST_CHUNK("spl = Spline.new()");

	// TEST: calling member function - should fail due to 'self' is nil, must use ':' operator in order to call member function
	LUA_GTEST_CHUNK_FAIL("spl.Save(nil)");
	{
		Spline* testResults = *state.GetGlobal<Spline*>("spl");
		EXPECT_FALSE(testResults->saveBaseCalled);
	}

	// TEST: calling member function
	LUA_GTEST_CHUNK("spl:Load(nil)");
	{
		Spline* testResults = *state.GetGlobal<Spline*>("spl");
		EXPECT_TRUE(testResults->loadBaseCalled);
	}

	// TEST: other object and upcasting brought to native code
	LUA_GTEST_CHUNK("spl = TerrainSpline.new()");
	{
		Spline* testResults = *state.GetGlobal<Spline*>("spl");
		EXPECT_TRUE(testResults != nullptr) << "Upcasting TerrainSpline to Spline failure";
	}

	// TEST: calling member function with same name (that hides other function due to different args)
	LUA_GTEST_CHUNK("spl:Save(KVSection.new(), true)");
	{
		TerrainSpline* testResults = *state.GetGlobal<TerrainSpline*>("spl");
		EXPECT_FALSE(testResults->saveBaseCalled);
		EXPECT_FALSE(testResults->saveOverrideCalled);
		EXPECT_TRUE(testResults->saveOverloadCalled);
	}

	// TEST: calling hidden member function which is under other name in Lua
	LUA_GTEST_CHUNK("spl = TerrainSpline.new(); spl:SaveStandard(nil)");
	{
		TerrainSpline* testResults = *state.GetGlobal<TerrainSpline*>("spl");
		EXPECT_FALSE(testResults->saveBaseCalled);
		EXPECT_TRUE(testResults->saveOverrideCalled);
		EXPECT_FALSE(testResults->saveOverloadCalled);
	}

	// TEST: calling member function
	LUA_GTEST_CHUNK("spl:Load(nil)");
	{
		Spline* testResults = *state.GetGlobal<Spline*>("spl");
		EXPECT_TRUE(testResults != nullptr) << "Upcasting TerrainSpline to Spline failure";
		EXPECT_FALSE(testResults->loadBaseCalled);
	}
}

//---------------------------------------------

TEST(EQSCRIPT_TESTS, SetGlobal)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();

	Spline* temp = PPNew Spline();
	{
		temp->name = "Some spline name";
		state.SetGlobal("testSpline", temp);
	}

	// TEST: spline from TestTable must be retrieved as well as it's name (tests binding in Lua)
	LUA_GTEST_CHUNK("EXPECT_EQ(\"Some spline name\", testSpline.name)");

	// TEST: retrieve from globals, check pointers, check name (paranoid about memory damage lol)
	{
		Spline* spline = *state.GetGlobal<Spline*>("testSpline");
		EXPECT_EQ(temp, spline);
		EXPECT_EQ(spline->name, EqStringRef("Some spline name"));
	}

	// TEST: calling member function on global
	LUA_GTEST_CHUNK("testSpline:Load(nil)");
	{
		EXPECT_TRUE(temp->loadBaseCalled);
	}

	delete temp;
}

TEST(EQSCRIPT_TESTS, TestGetGlobal)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();
	state.RegisterClass<TerrainSpline>();

	state.RunChunk("TestFunc = function(intVal, strVal) print(intVal, strVal, \"\\n\"); return 1500.0 / 3.0 end");
	state.RunChunk("TestValue = Spline.new()");
	state.RunChunk("TestValueUpcast = TerrainSpline.new()");
	state.RunChunk("TestNilValue = nil");
	state.RunChunk("TestNumberValue = 768127");
	state.RunChunk("TestStringValue = \"chars\"");

	// TEST: get function value
	{
		auto result = state.GetGlobal<esl::LuaFunctionRef>("TestFunc");
		ASSERT(result && result.value.IsValid());
	}

	// TEST: get spline value
	{
		auto result = state.GetGlobal<Spline*>("TestValue");
		ASSERT(result && result.value != nullptr);
	}

	// TEST: get upcasted spline value (TerrainSpline as Spline)
	{
		auto result = state.GetGlobal<Spline*>("TestValueUpcast");
		ASSERT(result && result.value != nullptr);
	}

	// TEST: get downcasted value failure (should be null)
	{
		auto result = state.GetGlobal<TerrainSpline*>("TestValue");
		ASSERT(!result);
	}

	// TEST: get nil value failure (should be null)
	{
		auto result = state.GetGlobal<TerrainSpline*>("TestNilValue");
		ASSERT(!result);
	}

	// TEST: get number values
	{
		auto result = state.GetGlobal<int8>("TestNumberValue");
		EXPECT_EQ(result.value, int8(768127));
	}

	{
		auto result = state.GetGlobal<int16>("TestNumberValue");
		EXPECT_EQ(result.value, int16(768127));
	}

	{
		auto result = state.GetGlobal<int32>("TestNumberValue");
		EXPECT_EQ(result.value, int32(768127));
	}
}

TEST(EQSCRIPT_TESTS, TestFunctionInvocations)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();
	state.RegisterClass<TerrainSpline>();

	state.RunChunk("TestFunc = function(intVal, strVal) print(intVal, strVal, \"\\n\"); return 1500 / 3 end");
	state.RunChunk("TestFunc2 = function() print(\"Simple function call\\n\") end");
	state.RunChunk("TestFunc4 = function() r = a + b end");

	// TEST: function with return value and arguments
	{
		auto funcResult = state.GetGlobal<esl::LuaFunctionRef>("TestFunc");

		using TestFunc = esl::runtime::FunctionCall<float, int, const char*>;
		TestFunc::Result result = TestFunc::Invoke(*funcResult, 1337, "Hello from C++ to Lua");
		if (result)
			EXPECT_EQ(result.value, 1500 / 3);
		else
			ASSERT_FAIL("Error while executing function TestFunc: %s\n", result.errorMessage.ToCString());
	}
	
	// TEST: function without return value (success must be false)
	{
		auto funcResult = state.GetGlobal<esl::LuaFunctionRef>("TestFunc2");

		using TestFunc = esl::runtime::FunctionCall<void>;
		TestFunc::Result result = TestFunc::Invoke(*funcResult);

		EXPECT_TRUE(result.success) << result.errorMessage;
	}

	// TEST: function calling nil (success must be false)
	{
		auto funcResult = state.GetGlobal<esl::LuaFunctionRef>("TestFunc3");

		using TestFunc = esl::runtime::FunctionCall<void>;
		TestFunc::Result result = TestFunc::Invoke(*funcResult);

		EXPECT_FALSE(result.success) << result.errorMessage;
	}

	// TEST: function calling with error
	{
		auto funcResult = state.GetGlobal<esl::LuaFunctionRef>("TestFunc4");

		using TestFunc = esl::runtime::FunctionCall<void>;
		TestFunc::Result result = TestFunc::Invoke(*funcResult);

		EXPECT_FALSE(result.success) << result.errorMessage;
	}
}

TEST(EQSCRIPT_TESTS, TestStrings)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RunChunk("TestString = \"string AAB value\"");
	state.SetGlobal("TestString2", "The Awesome String Value");

	EqStringRef testString = *state.GetGlobal<EqStringRef>("TestString");
	const char* testStringPtr = *state.GetGlobal<const char*>("TestString");

	EXPECT_EQ(testString.ToCString(), testStringPtr);
	EXPECT_EQ(testString, EqStringRef("string AAB value"));
	LUA_GTEST_CHUNK("EXPECT_EQ(TestString2, \"The Awesome String Value\")");
}

TEST(EQSCRIPT_TESTS, TestTables)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();
	state.RegisterClass<TerrainSpline>();

	state.RunChunk("TestTable = { keyA = \"string AAB value\", num = 1657 }");

	// TEST: get table and check if it's valid
	{
		esl::LuaTable tableRes = *state.GetGlobal<esl::LuaTable>("TestTable");
		EXPECT_TRUE(tableRes.IsValid());
	}

	// TEST: get a value from table
	{
		esl::LuaTable tableRes = *state.GetGlobal<esl::LuaTable>("TestTable");
		EXPECT_TRUE(tableRes.IsValid());

		EqStringRef str = *tableRes.Get<EqStringRef>("keyA");
		const int val = *tableRes.Get<int>("num");
		EXPECT_EQ(str, EqStringRef("string AAB value"));
		EXPECT_EQ(val, 1657);
		//Msg("Table has values %s, %d\n", str.ToCString(), val);
	}

	Spline* temp = PPNew Spline();

	// TEST: set a value in table
	{
		auto tableRes = state.GetGlobal<esl::LuaTable>("TestTable");
		ASSERT(tableRes && tableRes.value.IsValid());

		temp->name = "Some name";

		tableRes.value.Set("valueNum", 1337);
		tableRes.value.Set("stringValue", "This is a string set from C++");
		tableRes.value.Set(temp, "Spline as a key");
		tableRes.value["testSpline"] = temp;

		const int val = *tableRes.value.Get<int>("valueNum");
		EqStringRef str = *tableRes.value.Get<EqStringRef>("stringValue");
		EqStringRef str2 = *tableRes.value.Get<EqStringRef>(temp);

		EXPECT_EQ(val, 1337);
		EXPECT_EQ(str, EqStringRef("This is a string set from C++"));

		// This will fail because the value is boxed and we always pushing new userdata.
		// We need somehow to make comparison mechanism to do this between native and Lua.
		// Doing this all in Lua is pretty fine.
		// Also CRefPtr would work fine at this point
		//ASSERT(str2 != "Spline as a key");
		ASSERT(str2.Length() == 0);

		//Msg("Table has values %s, %d\n", str.ToCString(), val);
	}

	// TEST: set a function in table and call it with self as a table
	{
		state.RunChunk("TempFunction = function(self, arg2) print(\"Simple function call with self -\", self.valueNum, arg2,\"\\n\") end");

		auto tableRes = state.GetGlobal<esl::LuaTable>("TestTable");
		ASSERT(tableRes && tableRes.value.IsValid());

		auto funcResult = state.GetGlobal<esl::LuaFunctionRef>("TempFunction");

		tableRes.value.Set("func", *funcResult);

		using TestFunc = esl::runtime::FunctionCall<void, const esl::LuaTableRef&, int>;
		TestFunc::Result result = TestFunc::Invoke(*funcResult, *tableRes, 999666);

		EXPECT_TRUE(result.success) << result.errorMessage;
	}

	// TEST: spline from TestTable must be retrieved as well as it's name (tests native getter)
	{
		auto tableRes = esl::runtime::GetGlobal<esl::LuaTable>(stateTest, "TestTable");
		ASSERT(tableRes && tableRes.value.IsValid());
		
		const Spline& splineRef = tableRes.value["testSpline"];
		EXPECT_EQ(splineRef.name, EqStringRef("Some name"));

		Spline* spline = tableRes.value["testSpline"];
		EXPECT_EQ(spline->name, EqStringRef("Some name"));

		// Check that object was not copied (testing ArrayOpProxy deduction)
		EXPECT_EQ(&splineRef, spline);
		EXPECT_EQ(spline, temp);
	}

	delete temp;
}

static bool ValueTest(const Spline* test)
{
	return test != nullptr;
}

int ValueTestWithScriptState(esl::ScriptState state, int valueA, int valueB, int valueC)
{
	return valueB;
}

TEST(EQSCRIPT_TESTS, TestCFunction)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<Spline>();

	Spline* spline = PPNew Spline();
	spline->name = "Spline of test_globals";
	state.SetGlobal("spl", spline);
	state.SetGlobal("TestCFunction", EQSCRIPT_CFUNC(ValueTest));
	state.SetGlobal("TestCFunction2", EQSCRIPT_CFUNC(ValueTestWithScriptState));
	
	// TEST: C function call with arguments (nil)
	LUA_GTEST_CHUNK("EXPECT_EQ(TestCFunction(testValue), false)");

	// TEST: C function call with arguments
	LUA_GTEST_CHUNK("EXPECT_EQ(TestCFunction(spl), true)");

	// TEST: C function call which has Lua State as first argument
	LUA_GTEST_CHUNK("EXPECT_EQ(TestCFunction2(555, 968, 782), 968)");

	delete spline;
}

struct TestRefPtr : public RefCountedObject<TestRefPtr>
{
	TestRefPtr() = default;
	TestRefPtr(int& controlValue)
		: controlValue(controlValue)
	{
	}

	~TestRefPtr()
	{
		controlValue = 0xFEDABEEF;
	}

	int& controlValue = value;
	int					value{ 0 };
	EqString			strValue;
};

EQSCRIPT_BIND_TYPE_NO_PARENT(TestRefPtr, "TestRefPtr", esl::REF_PTR)
EQSCRIPT_TYPE_BEGIN(TestRefPtr)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_VAR(value)
	EQSCRIPT_BIND_VAR(strValue)
EQSCRIPT_TYPE_END

TEST(EQSCRIPT_TESTS, RefPtrDereference)
{
	int controlValue = 0xDEADBEEF;

	{
		LuaStateTest stateTest;
		esl::ScriptState state(stateTest);
		state.RegisterClass<TestRefPtr>();

		// TEST: refptr owned by lua, dereferenced by C++
		{
			CRefPtr<TestRefPtr> testPush = CRefPtr_new(TestRefPtr, controlValue);
			state.SetGlobal("testRefPtr", testPush);

			EXPECT_EQ(testPush->Ref_Count(), 2);
			EXPECT_EQ(controlValue, 0xDEADBEEF);
		}

		// TEST: refptr still owns pointer
		EXPECT_NE(controlValue, 0xFEDABEEF);
	}

	// TEST: refptr deferenced by Lua GC destructor call
	EXPECT_EQ(controlValue, 0xFEDABEEF);
}

static void RefPtrTestNotNull(const CRefPtr<TestRefPtr>& testPtr)
{
	EXPECT_TRUE(testPtr != nullptr);

	// Lua owns this as well as binder
	EXPECT_EQ(testPtr->Ref_Count(), 2);
}

TEST(EQSCRIPT_TESTS, RefPtrFromLua)
{
	CRefPtr<TestRefPtr> testGet;

	{
		LuaStateTest stateTest;
		esl::ScriptState state(stateTest);
		state.RegisterClass<TestRefPtr>();

		state.SetGlobal("TestCFunction", EQSCRIPT_CFUNC(RefPtrTestNotNull));

		// TEST: refptr created inside lua
		LUA_GTEST_CHUNK("testValue = TestRefPtr.new(); testValue.value = 555; testValue.strValue = 'Hi from Lua'");

		// TEST: refptr is passed as argument to function
		LUA_GTEST_CHUNK("TestCFunction(testValue)");

		testGet = *state.GetGlobal<CRefPtr<TestRefPtr>>("testValue");
		EXPECT_EQ(testGet->Ref_Count(), 2);
	}
	
	// TEST: only C++ must own this object
	EXPECT_EQ(testGet->Ref_Count(), 1);

	EXPECT_EQ(testGet->value, 555);
	EXPECT_EQ(testGet->strValue, EqStringRef("Hi from Lua"));
}

struct TestInheritRefPtr : public TestRefPtr
{
	TestInheritRefPtr() = default;
	TestInheritRefPtr(int& controlValue)
		: TestRefPtr(controlValue)
	{
	}

	bool extraValue{ false };
};

EQSCRIPT_BIND_TYPE_WITH_PARENT(TestInheritRefPtr, TestRefPtr, "TestInheritRefPtr")
EQSCRIPT_TYPE_BEGIN(TestInheritRefPtr)
	EQSCRIPT_BIND_VAR(extraValue)
EQSCRIPT_TYPE_END

TEST(EQSCRIPT_TESTS, RefPtrInheritanceTest)
{
	int controlValue = 0xDEADBEEF;

	{
		LuaStateTest stateTest;
		esl::ScriptState state(stateTest);
		state.RegisterClass<TestRefPtr>();
		state.RegisterClass<TestInheritRefPtr>();

		// TEST: refptr owned by lua, dereferenced by C++
		{
			CRefPtr<TestInheritRefPtr> testPush = CRefPtr_new(TestInheritRefPtr, controlValue);
			state.SetGlobal("testRefPtr", testPush);

			EXPECT_EQ(testPush->Ref_Count(), 2);
			EXPECT_EQ(controlValue, 0xDEADBEEF);
		}

		// TEST: refptr still owns pointer
		EXPECT_NE(controlValue, 0xFEDABEEF);
	}

	// TEST: refptr deferenced by Lua GC destructor call
	EXPECT_EQ(controlValue, 0xFEDABEEF);
}

struct TestWeakPtr : public WeakRefObject<TestWeakPtr>
{
	int				value{ 555 };
};

EQSCRIPT_BIND_TYPE_NO_PARENT(TestWeakPtr, "TestRefPtr", esl::WEAK_REF)
EQSCRIPT_TYPE_BEGIN(TestWeakPtr)
	EQSCRIPT_BIND_VAR(value)
EQSCRIPT_TYPE_END

static void RuntimeErrorWithWeakPtrArg(TestWeakPtr& weakObj)
{
	ASSERT_FAIL("should be unreachable due to Lua error");
}

// arguments as pointers are optional
static void PassWithWeakPtrArg(TestWeakPtr* weakObj)
{
	ASSERT_EQ(weakObj, nullptr);
}

static bool IsWeakNil(const TestWeakPtr* weakObj)
{
	return weakObj == nullptr;
}

TEST(EQSCRIPT_TESTS, WeakPtrTest)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);
	state.RegisterClass<TestWeakPtr>();

	state.SetGlobal("isweaknil", EQSCRIPT_CFUNC(IsWeakNil));

	// TEST: weakptr owned by C++ (they are only owned by C++) grabbed by Lua
	{
		TestWeakPtr testPush;
		state.SetGlobal("testWeakPtr", testPush);

		ASSERT_EQ(testPush.GetWeakHandle()->Ref_Count(), 1);

		LUA_GTEST_CHUNK("EXPECT_EQ(testWeakPtr.value, 555)");
	}

	// TEST: pass argument and get runtime error
	{
		state.SetGlobal("TestFuncRef", EQSCRIPT_CFUNC(RuntimeErrorWithWeakPtrArg));
		LUA_GTEST_CHUNK_FAIL("TestFuncRef(testWeakPtr)");
	}

	// TEST: pass argument
	{
		state.SetGlobal("TestFuncPtr", EQSCRIPT_CFUNC(PassWithWeakPtrArg));
		LUA_GTEST_CHUNK("TestFuncPtr(testWeakPtr)");
	}

	// TEST: weakptr is nil
	LUA_GTEST_CHUNK("EXPECT_TRUE(isweaknil(testWeakPtr))");
	LUA_GTEST_CHUNK_FAIL("testWeakPtr.value = 111");
}

struct TestInheritWeakPtr : public TestWeakPtr
{
	int				otherValue{ 9999 };
};

EQSCRIPT_BIND_TYPE_WITH_PARENT(TestInheritWeakPtr, TestWeakPtr, "TestInheritWeakPtr")
	EQSCRIPT_TYPE_BEGIN(TestInheritWeakPtr)
	EQSCRIPT_BIND_VAR(otherValue)
EQSCRIPT_TYPE_END

TEST(EQSCRIPT_TESTS, WeakPtrBinderInheritanceTest)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);
	state.RegisterClass<TestWeakPtr>();
	state.RegisterClass<TestInheritWeakPtr>();

	// TEST: weakptr owned by C++ (they are only owned by C++) grabbed by Lua
	{
		TestInheritWeakPtr testPush;
		state.SetGlobal("testWeakPtr", testPush);

		ASSERT_EQ(testPush.GetWeakHandle()->Ref_Count(), 1);

		LUA_GTEST_CHUNK("EXPECT_EQ(testWeakPtr.value, 555)");
	}

	// TEST: weakptr is nil
	LUA_GTEST_CHUNK_FAIL("testWeakPtr.value = 111");
}

struct TestEvent
{
	ESL_DECLARE_EVENT(Event);
};

EQSCRIPT_BIND_TYPE_NO_PARENT(TestEvent, "TestEvent", esl::BY_REF)
EQSCRIPT_TYPE_BEGIN(TestEvent)
	EQSCRIPT_BIND_EVENT(Event)
EQSCRIPT_TYPE_END

TEST(EQSCRIPT_TESTS, TestNativeEvent)
{
	TestEvent* evtTestObj = PPNew TestEvent();

	{
		LuaStateTest stateTest;
		esl::ScriptState state(stateTest);

		state.RegisterClass<TestEvent>();
		state.SetGlobal("evtTest", evtTestObj);

		// TEST: lambda function binder
		state.SetGlobal("TestCFunction", EQSCRIPT_CFUNC(+[](const EqStringRef& message) {
			EXPECT_EQ(EqStringRef("Event Called"), message);
		}));

		// TEST: event handlers added
		LUA_GTEST_CHUNK("testHandle = evtTest.Event:AddHandler(function(msg) EXPECT_EQ(msg, 'Event Called') end)");
		EXPECT_EQ(evtTestObj->m_eslEventEvent.GetHandlerCount(), 1);

		// TEST: call event from native code
		ESL_DECLARE_EVENT_CALL(evtTestObj, Event, const EqString&);
		ESL_CALL_EVENT(Event, "Event Called");

		LUA_GTEST_CHUNK("evtTest.Event:RemoveHandler(testHandle)");

		// TEST: handler removed
		EXPECT_EQ(evtTestObj->m_eslEventEvent.GetHandlerCount(), 0);

		// TEST: re-add event
		LUA_GTEST_CHUNK("testHandle = evtTest.Event:AddHandler(TestCFunction)");
		EXPECT_EQ(evtTestObj->m_eslEventEvent.GetHandlerCount(), 1);
	}

	// TEST: handler remove due to GC of Handle and Lua state closed
	EXPECT_EQ(evtTestObj->m_eslEventEvent.GetHandlerCount(), 0);

	delete evtTestObj;
}

struct OperatorTests
{
	int value;
	maVec3 vecValue{ 0.0f, -4.0f, 8.0f };
	maVec3& GetVecValue() { return vecValue; }
};

static void ToStringTest(const OperatorTests& v, char* dest, const int destSize)
{
	snprintf(dest, destSize, "current value: %d", v.value);
}

static maTransform GetTransformValueTest()
{
	return maTransform(maVec3(1.0f, 4.0f, 10.0f), qidentity);
}

static const maTransform& GetTransformRefTest()
{
	static maTransform trs(maVec3(2.0f, 6.0f, 8.0f), qidentity);
	return trs;
}

static const maTransform& GetTransformRefTest2()
{
	static maTransform trs2(maVec3(2.0f, 6.0f, 8.0f), qidentity);
	return trs2;
}

EQSCRIPT_BIND_TYPE_NO_PARENT(OperatorTests, "TestOperators", esl::BY_VALUE)
EQSCRIPT_TYPE_BEGIN(OperatorTests)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_OP_TOSTRING(ToStringTest)

	// currently no point to test every operator because their 
	// implementation is completely user-defined, ESL does not handle anything.

	EQSCRIPT_BIND_VAR(value)
	EQSCRIPT_BIND_VAR(vecValue)
	EQSCRIPT_BIND_FUNC(GetVecValue)
EQSCRIPT_TYPE_END

TEST(EQSCRIPT_TESTS, TestOperatorBinding)
{
	{
		LuaStateTest stateTest;
		esl::ScriptState state(stateTest);

		state.RegisterClass<OperatorTests>();

		LUA_GTEST_CHUNK("test = TestOperators.new(); test.value = 545999");

		LUA_GTEST_CHUNK("valueCopy = test.vecValue:Clone()");
		LUA_GTEST_CHUNK("test.vecValue = test.vecValue + Vector3D.new(1.0, 4.0, 8.0)");

		LUA_GTEST_CHUNK("EXPECT_EQ(valueCopy.x, 0.0)");
		LUA_GTEST_CHUNK("EXPECT_EQ(test.vecValue.x, 1.0)");
		LUA_GTEST_CHUNK("EXPECT_EQ(test.vecValue.y, 0.0)");
		LUA_GTEST_CHUNK("EXPECT_EQ(test.vecValue.z, 16.0)");

		// TEST: tostring operator
		LUA_GTEST_CHUNK("EXPECT_EQ(tostring(test), 'current value: 545999')");
	}

	// TEST: value consistency matching (as bug appeared with BY_VALUE references)
	{
		LuaStateTest stateTest;
		esl::ScriptState state(stateTest);

		state.SetGlobal("GetTransformValueTest", EQSCRIPT_CFUNC(GetTransformValueTest));
		state.SetGlobal("GetTransformRefTest", EQSCRIPT_CFUNC(GetTransformRefTest));
		state.SetGlobal("GetTransformRefTest2", EQSCRIPT_CFUNC(GetTransformRefTest2));
		
		LUA_GTEST_CHUNK("trs = GetTransformValueTest()");
		LUA_GTEST_CHUNK("trsRef = GetTransformRefTest()");
		LUA_GTEST_CHUNK("trsRef2 = GetTransformRefTest2()");

		LUA_GTEST_CHUNK("newPos = Vector3D.new(1.0, 4.0, 10.0)");
		LUA_GTEST_CHUNK("storedPos = trs.t");
		LUA_GTEST_CHUNK("storedRot = trs.r");	// this should not affect line above
		LUA_GTEST_CHUNK("local resultPos = storedPos + newPos") << " - assigning trs.r value to storedRot should not affect storedPos";

		LUA_GTEST_CHUNK("newPos2 = Vector3D.new(1.0, 4.0, 10.0)");
		LUA_GTEST_CHUNK("storedPos2 = trsRef.t");
		LUA_GTEST_CHUNK("storedRot2 = trsRef.r");	// this should not affect line above
		LUA_GTEST_CHUNK("local resultPos2 = storedPos + newPos2") << " - assigning trs.r value to storedRot2 should not affect storedPos2";

		// __eq operator test
		LUA_GTEST_CHUNK("EXPECT_EQ(trsRef.t, trsRef2.t)");
	}
}

struct ByValueTests
{
	ByValueTests() = default;
	ByValueTests(ByValueTests&& other) noexcept
		: value(std::move(other.value))
		, usedCopyConstructor(other.usedCopyConstructor)
		, isMoved(true)
	{
	}
	ByValueTests(const ByValueTests& other) 
		: value(other.value)
		, usedCopyConstructor(true)
	{
	}
	int		value{ -1 };
	bool	usedCopyConstructor { false };
	bool	isMoved{ false };
};

EQSCRIPT_BIND_TYPE_NO_PARENT(ByValueTests, "ByValueTests", esl::BY_VALUE)
EQSCRIPT_TYPE_BEGIN(ByValueTests)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(const ByValueTests&)
	EQSCRIPT_BIND_VAR(value)
	EQSCRIPT_BIND_VAR(usedCopyConstructor)
	EQSCRIPT_BIND_VAR(isMoved)
EQSCRIPT_TYPE_END

ByValueTests& ByValueBypassFunc(const esl::ScriptState& scriptState, ByValueTests& ref)
{
	return ref;
}

esl::Object<ByValueTests> ByValueBypassFuncObj(const esl::ScriptState& scriptState, const esl::Object<ByValueTests>& ref)
{
	if (ref)
	{
		EXPECT_TRUE(ref);
		EXPECT_EQ(ref->value, 888666); // set in C++

		ref->value = 555;
	}

	EXPECT_EQ(esl::binder::ObjectIndexGetter::Get(ref), 1);
	return ref;
}

TEST(EQSCRIPT_TESTS, TestByValue)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<ByValueTests>();

	ByValueTests* testValue = PPNew ByValueTests();
	testValue->value = 888999;

	// copy to Lua
	state.SetGlobal("testByValue", testValue);

	// this must be safe for BY_VALUE types
	delete testValue;

	// TEST: should copy object
	LUA_GTEST_CHUNK("EXPECT_EQ(testByValue.value, 888999)");
	LUA_GTEST_CHUNK("EXPECT_EQ(testByValue.usedCopyConstructor, true)");
	LUA_GTEST_CHUNK("EXPECT_EQ(testByValue.isMoved, false)");

	// TEST: should not use copy constructor
	LUA_GTEST_CHUNK("test2 = ByValueTests.new(); test2.value = 4444; EXPECT_EQ(test2.usedCopyConstructor, false); EXPECT_EQ(test2.isMoved, false)");

	// TEST: should use copy constructor and not be moved
	LUA_GTEST_CHUNK("test3 = ByValueTests.new(test2); EXPECT_EQ(test3.usedCopyConstructor, true); EXPECT_EQ(test3.isMoved, false)");

	// TEST: should give a reference to object in Lua
	{
		LUA_GTEST_CHUNK("test4 = ByValueTests.new(); test4.value = 4444");
		ByValueTests& test4 = *state.GetGlobal<ByValueTests&>("test4");

		EXPECT_EQ(test4.value, 4444);
		EXPECT_FALSE(test4.isMoved);
		EXPECT_FALSE(test4.usedCopyConstructor);

		// we can access object which is in Lua to modify
		test4.value = 888666;
		LUA_GTEST_CHUNK("EXPECT_EQ(test4.value, 888666)");
	}

	state.SetGlobal("TestRefArgument", EQSCRIPT_CFUNC(+[](const ByValueTests& ref, const int checkValue) {
		EXPECT_EQ(ref.value, checkValue);
		EXPECT_FALSE(ref.isMoved);
		EXPECT_FALSE(ref.usedCopyConstructor);
	}));

	state.SetGlobal("TestPtrArgument", EQSCRIPT_CFUNC(+[](ByValueTests* ptr, const int checkValue) {
		EXPECT_EQ(ptr->value, checkValue);
		EXPECT_FALSE(ptr->isMoved);
		EXPECT_FALSE(ptr->usedCopyConstructor);
	}));

	state.SetGlobal("ByValueBypassFunc", EQSCRIPT_CFUNC(ByValueBypassFunc));
	state.SetGlobal("ByValueBypassFuncObj", EQSCRIPT_CFUNC(ByValueBypassFuncObj));

	// TEST: value should not be copied or moved when passed as argument
	LUA_GTEST_CHUNK("TestRefArgument(test4, 888666)");
	LUA_GTEST_CHUNK("TestPtrArgument(test2, 4444)");

	// TEST: use bypassing same reference, should not use copy constructor
	LUA_GTEST_CHUNK("testRet = ByValueBypassFunc(test4)");
	LUA_GTEST_CHUNK("EXPECT_EQ(testRet.isMoved, false)");
	LUA_GTEST_CHUNK("EXPECT_EQ(testRet.usedCopyConstructor, false)");

	// TEST: use bypass reference, must be the same object
	LUA_GTEST_CHUNK("testRet = ByValueBypassFuncObj(test4, 4)");
	LUA_GTEST_CHUNK("EXPECT_EQ(testRet, test4)");
	LUA_GTEST_CHUNK("EXPECT_EQ(test4.value, 555)");
	LUA_GTEST_CHUNK("EXPECT_EQ(testRet.value, 555)");
	LUA_GTEST_CHUNK("EXPECT_EQ(testRet.isMoved, false)");
	LUA_GTEST_CHUNK("EXPECT_EQ(testRet.usedCopyConstructor, false)");
}

TEST(EQSCRIPT_TESTS, ShouldNotGrowStack)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	// Test 1: call function
	{
		state.RunChunk("TestFunc = function() return 0x4444 end");

		esl::LuaFunctionRef funcRef = *state.GetGlobal<esl::LuaFunctionRef>("TestFunc");

		using TestFuncCall = esl::runtime::FunctionCall<int>;

		const int top = lua_gettop(state);
		{
			for (int i = 0; i < 10000; ++i)
			{
				const int value = *TestFuncCall::Invoke(funcRef);
				ASSERT_EQ(value, 0x4444);
			}
		}

		ASSERT_EQ(top, lua_gettop(state));
	}
}

struct ConstTest
{
	int testValue = 42;

	mutable bool constFuncCalled = false;
	bool nonConstFuncCalled = false;

	void ConstFunc() const
	{
		constFuncCalled = true;
	}

	void NonConstFunc()
	{
		nonConstFuncCalled = true;
	}

	const ConstTest& GetConstThis() const 
	{
		return *this;
	}

	ConstTest& GetNonConstThis() const
	{
		return *const_cast<ConstTest*>(this);
	}
};

EQSCRIPT_BIND_TYPE_NO_PARENT(ConstTest, "ConstTest", esl::BY_REF)
EQSCRIPT_TYPE_BEGIN(ConstTest)
	EQSCRIPT_BIND_VAR(testValue)

	EQSCRIPT_BIND_FUNC(NonConstFunc)
	EQSCRIPT_BIND_FUNC(ConstFunc)
	EQSCRIPT_BIND_FUNC(GetConstThis)
	EQSCRIPT_BIND_FUNC(GetNonConstThis)
EQSCRIPT_TYPE_END

TEST(EQSCRIPT_TESTS, ShouldFailCallingNonConstMembers)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<ConstTest>();

	ConstTest testNonConst;
	{
		state.SetGlobal("testNonConst", testNonConst);

		LUA_GTEST_CHUNK("testNonConst:NonConstFunc()");
		LUA_GTEST_CHUNK("testNonConst:ConstFunc()");
		ASSERT_EQ(testNonConst.nonConstFuncCalled, true);
		ASSERT_EQ(testNonConst.constFuncCalled, true);
	}
	{
		LUA_GTEST_CHUNK_FAIL("testConst:GetConstThis():NonConstFunc()");
	}
	{
		const ConstTest testConst;
		state.SetGlobal("testConst", testConst);

		LUA_GTEST_CHUNK_FAIL("testConst:NonConstFunc()");
		LUA_GTEST_CHUNK("testConst:ConstFunc()");
		ASSERT_EQ(testConst.nonConstFuncCalled, false);
		ASSERT_EQ(testConst.constFuncCalled, true);

		LUA_GTEST_CHUNK("testConst:GetNonConstThis():NonConstFunc()");
		ASSERT_EQ(testConst.nonConstFuncCalled, true);
	}
}

static ConstTest returnTestConst;
static const ConstTest& TestFuncReturnConstRef()
{
	return returnTestConst;
}

static const ConstTest* TestFuncReturnConstPtr()
{
	return &returnTestConst;
}

static void TestFuncWithNonConstPtr(ConstTest* ptr)
{
	ASSERT_FAIL("Should not be called");
}

static void TestFuncWithNonConstRef(ConstTest& ptr)
{
	ASSERT_FAIL("Should not be called");
}

TEST(EQSCRIPT_TESTS, ShouldFailToModifyConstVars)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<ConstTest>();

	state.SetGlobal("funcReturnConstRef", EQSCRIPT_CFUNC(TestFuncReturnConstRef));
	state.SetGlobal("funcReturnConstPtr", EQSCRIPT_CFUNC(TestFuncReturnConstPtr));
	state.SetGlobal("funcWithNonConstRef", EQSCRIPT_CFUNC(TestFuncWithNonConstPtr));
	state.SetGlobal("funcWithNonConstPtr", EQSCRIPT_CFUNC(TestFuncWithNonConstRef));
	state.RunChunk("constRef = funcReturnConstRef()");
	state.RunChunk("constPtr = funcReturnConstPtr()");

	{
		LUA_GTEST_CHUNK_FAIL("constRef.testValue = 333") << " - reference";
		LUA_GTEST_CHUNK_FAIL("constPtr.testValue = 666") << " - pointer";
	}
	{
		LUA_GTEST_CHUNK_FAIL("funcWithNonConstRef(constRef)") << " - reference";
		LUA_GTEST_CHUNK_FAIL("funcWithNonConstRef(constPtr)") << " - pointer";

		LUA_GTEST_CHUNK_FAIL("funcWithNonConstPtr(constRef)") << " - reference";
		LUA_GTEST_CHUNK_FAIL("funcWithNonConstPtr(constPtr)") << " - pointer";
	}
}

static int testFuncCalled = 0;
static void TestFuncWithConstPtr(const ConstTest* ptr)
{
	// should call
	++testFuncCalled;
}

static void TestFuncWithConstRef(const ConstTest& ptr)
{
	// should call
	++testFuncCalled;
}

TEST(EQSCRIPT_TESTS, PassingConstValuesToFunctions)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	state.RegisterClass<ConstTest>();

	state.SetGlobal("funcReturnConstRef", EQSCRIPT_CFUNC(TestFuncReturnConstRef));
	state.SetGlobal("funcReturnConstPtr", EQSCRIPT_CFUNC(TestFuncReturnConstPtr));
	state.SetGlobal("funcWithConstRef", EQSCRIPT_CFUNC(TestFuncWithConstPtr));
	state.SetGlobal("funcWithConstPtr", EQSCRIPT_CFUNC(TestFuncWithConstRef));
	state.RunChunk("constRef = funcReturnConstRef()");
	state.RunChunk("constPtr = funcReturnConstPtr()");

	testFuncCalled = 0;
	{
		LUA_GTEST_CHUNK("funcWithConstRef(constRef)") << " - reference";
		LUA_GTEST_CHUNK("funcWithConstRef(constPtr)") << " - pointer";

		LUA_GTEST_CHUNK("funcWithConstPtr(constRef)") << " - reference";
		LUA_GTEST_CHUNK("funcWithConstPtr(constPtr)") << " - pointer";
	}
	ASSERT(testFuncCalled == 4);
}

struct BindTest
{
	int value;
};

EQSCRIPT_BIND_TYPE_NO_PARENT(BindTest, "BindTest", esl::BY_VALUE)
EQSCRIPT_TYPE_BEGIN(BindTest)
	EQSCRIPT_BIND_VAR(value)
EQSCRIPT_TYPE_END

//---------------------------------------------------

struct KVDescNested
{
	DEFINE_KEYVALUES_DESC();
	bool	enable{ false };
};

BEGIN_KEYVALUES_DESC(KVDescNested)
	KV_DESC_VALUE(enable, 0)
END_KEYVALUES_DESC

struct KVDescObject
{
	DEFINE_KEYVALUES_DESC();
	int				count{ 1 };
	ETestTyped		mode{ TEST_TYPED_ENUM_1 };
	KVDescNested	nested;
};

BEGIN_KEYVALUES_FLAGS_DESC(ETestTyped)
	KV_FLAG_DESC(TEST_TYPED_ENUM_1, "first")
	KV_FLAG_DESC(TEST_TYPED_ENUM_2, "second")
END_KEYVALUES_FLAGS_DESC

BEGIN_KEYVALUES_DESC(KVDescObject)
	KV_DESC_FIELD(count)
	KV_DESC_ENUM(mode, ETestTyped)
	KV_DESC_EMBEDDED(nested)
END_KEYVALUES_DESC

EQSCRIPT_BIND_TYPE_NO_PARENT(KVDescObject, "KVDescObject", esl::BY_REF)
EQSCRIPT_TYPE_BEGIN(KVDescObject)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_VAR(count)
	EQSCRIPT_BIND_KVDESC()
EQSCRIPT_TYPE_END

TEST(EQSCRIPT_TESTS, KVDesc)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);
	state.RegisterClass<KVDescObject>();

	LUA_GTEST_CHUNK("fields = KVDescObject.GetDescFields() assert(#fields == 3)");
	LUA_GTEST_CHUNK("assert(fields[1].name == 'count' and fields[1].type == 'int' and fields[1].count == 1)");
	LUA_GTEST_CHUNK("assert(fields[2].type == 'enum' and fields[2].values[2].name == 'second' and fields[2].values[2].value == 1)");
	LUA_GTEST_CHUNK("assert(fields[3].type == 'section' and fields[3].fields[1].type == 'bool' and fields[3].fields[1].valueIndex == 0)");

	LUA_GTEST_CHUNK("a = KVDescObject.new() a.count = 5 section = KVSection.new() a:WriteDesc(section)");
	LUA_GTEST_CHUNK("b = KVDescObject.new() b:ParseDesc(section) assert(b.count == 5)");

	KVSection diff;
	KVDescObject from, to;
	to.count = 3;
	esl::kvdesc::WriteDescDiff(to, diff, from);
	EXPECT_EQ(diff.KeyCount(), 1);
	LUA_GTEST_CHUNK("a:WriteDescDiff(section, b)");
}

static int s_gcRefAlive = 0;
static int s_gcOwnedAlive = 0;

struct GCRefObject : public RefCountedObject<GCRefObject>
{
	GCRefObject() { ++s_gcRefAlive; }
	~GCRefObject() { --s_gcRefAlive; }
};

struct GCOwnedObject
{
	GCOwnedObject() { ++s_gcOwnedAlive; }
	~GCOwnedObject() { --s_gcOwnedAlive; }
};

struct GCTrivialValue
{
	int value{ 5 };
};

EQSCRIPT_BIND_TYPE_NO_PARENT(GCRefObject, "GCRefObject", esl::REF_PTR)
EQSCRIPT_TYPE_BEGIN(GCRefObject)
	EQSCRIPT_BIND_CONSTRUCTOR()
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_NO_PARENT(GCOwnedObject, "GCOwnedObject", esl::BY_REF)
EQSCRIPT_TYPE_BEGIN(GCOwnedObject)
	EQSCRIPT_BIND_CONSTRUCTOR()
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_NO_PARENT(GCTrivialValue, "GCTrivialValue", esl::BY_VALUE)
EQSCRIPT_TYPE_BEGIN(GCTrivialValue)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_VAR(value)
EQSCRIPT_TYPE_END

// makes garbage and collects it in another thread
static void CollectGarbageInThread(const esl::ScriptState& state)
{
	class CGCThread : public Threading::CEqThread
	{
	public:
		CGCThread(const esl::ScriptState& state) : m_state(state) {}
		int Run() override
		{
			// enough for several cycles
			for (int i = 0; i < 100; ++i)
				m_state.GCStepInThread(1024);
			return 0;
		}
		const esl::ScriptState& m_state;
	};

	state.RegisterClass<GCRefObject>();
	state.RegisterClass<GCOwnedObject>();
	state.RegisterClass<GCTrivialValue>();

	state.GCStop();
	LUA_GTEST_CHUNK("keep = GCRefObject.new() for i=1,100 do local a, b, c = GCRefObject.new(), GCOwnedObject.new(), GCTrivialValue.new() assert(c.value == 5) end");
	EXPECT_EQ(s_gcRefAlive, 101);
	EXPECT_EQ(s_gcOwnedAlive, 100);

	CGCThread thread(state);
	thread.StartThread("LuaGC");
	thread.StopThread();

	// collected, but not destroyed by the other thread
	EXPECT_EQ(s_gcRefAlive, 101);
	EXPECT_EQ(s_gcOwnedAlive, 100);
}

TEST(EQSCRIPT_TESTS, GCStepInThread)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);
	CollectGarbageInThread(state);

	// any other GC function destroys them
	state.GCStop();
	EXPECT_LE(s_gcRefAlive, 2);		// the last object may still be on the stack of Lua
	EXPECT_LE(s_gcOwnedAlive, 1);

	// the usual collection destroys at once
	LUA_GTEST_CHUNK("keep = nil");
	state.GCCollect();
	state.GCCollect();
	EXPECT_EQ(s_gcRefAlive, 0);
	EXPECT_EQ(s_gcOwnedAlive, 0);
}

TEST(EQSCRIPT_TESTS, GCStepInThreadCloseState)
{
	{
		LuaStateTest stateTest;
		CollectGarbageInThread(esl::ScriptState(stateTest));
	}
	EXPECT_EQ(s_gcRefAlive, 0);
	EXPECT_EQ(s_gcOwnedAlive, 0);
}

#ifdef USE_ASSERTS
// true if no thread uses Lua, checked by another thread
static bool IsLuaAccessFree()
{
	class CCheckThread : public Threading::CEqThread
	{
	public:
		int Run() override
		{
			Threading::CEqScopedWriteAccess access(esl::runtime::g_luaAccess, "CCheckThread");
			isFree = access.GetConflict() == nullptr;
			return 0;
		}
		bool isFree{ false };
	};

	CCheckThread thread;
	thread.StartThread("CheckLuaAccess");
	thread.StopThread();
	return thread.isFree;
}

static void FailWithLuaAccess(const esl::ScriptState& state)
{
	esl::runtime::StackGuard g(state);
	state.ThrowError("test error");
}

TEST(EQSCRIPT_TESTS, ThreadAccess)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);
	EXPECT_TRUE(IsLuaAccessFree());

	state.SetGlobal("isAccessFree", EQSCRIPT_CFUNC(IsLuaAccessFree));
	EXPECT_TRUE(state.RunChunk("assert(isAccessFree() == false)"));
	EXPECT_TRUE(IsLuaAccessFree());

	{
		esl::runtime::StackGuard g(state);
		EXPECT_FALSE(IsLuaAccessFree());
	}
	EXPECT_TRUE(IsLuaAccessFree());

	// an error leaves the native function without return
	state.SetGlobal("failFunc", EQSCRIPT_CFUNC(FailWithLuaAccess));
	EXPECT_FALSE(state.CallFunction<void>("failFunc"));
	EXPECT_FALSE(state.RunChunk("failFunc()"));
	EXPECT_TRUE(IsLuaAccessFree());
}
#endif // USE_ASSERTS

//---------------------------------------------------
// Type checks

struct CheckedObject
{
	int			GetNumber() const { return number; }

	maVec3					vec{ 1.0f, 2.0f, 3.0f };
	int						number{ 7 };
	bool					flag{ true };
	EqString				str{ "text" };
	esl::LuaFunctionRef		func;
	CRefPtr<TestRefPtr>		refPtr;
	TestRefPtr*				rawPtr{ nullptr };
};

struct CheckedOtherObject
{
	int			values[32]{ 0 };
};

EQSCRIPT_BIND_TYPE_NO_PARENT(CheckedObject, "CheckedObject", esl::BY_REF)
EQSCRIPT_TYPE_BEGIN(CheckedObject)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_FUNC(GetNumber)
	EQSCRIPT_BIND_VAR(vec)
	EQSCRIPT_BIND_VAR(number)
	EQSCRIPT_BIND_VAR(flag)
	EQSCRIPT_BIND_VAR(str)
	EQSCRIPT_BIND_VAR(func)
	EQSCRIPT_BIND_VAR(refPtr)
	EQSCRIPT_BIND_VAR(rawPtr)
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_NO_PARENT(CheckedOtherObject, "CheckedOtherObject", esl::BY_REF)
EQSCRIPT_TYPE_BEGIN(CheckedOtherObject)
	EQSCRIPT_BIND_CONSTRUCTOR()
EQSCRIPT_TYPE_END

TEST(EQSCRIPT_TESTS, ShouldFailToSetVariableOfWrongType)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);
	state.RegisterClass<CheckedObject>();
	state.RegisterClass<CheckedOtherObject>();
	state.RegisterClass<TestRefPtr>();

	CheckedObject object;
	state.SetGlobal("obj", &object);

	LUA_GTEST_CHUNK_FAIL("obj.vec = 5");
	LUA_GTEST_CHUNK_FAIL("obj.vec = nil");
	LUA_GTEST_CHUNK_FAIL("obj.vec = CheckedOtherObject.new()");
	LUA_GTEST_CHUNK_FAIL("obj.number = 'abc'");
	LUA_GTEST_CHUNK_FAIL("obj.number = nil");
	LUA_GTEST_CHUNK_FAIL("obj.flag = 1");
	LUA_GTEST_CHUNK_FAIL("obj.str = 5");
	LUA_GTEST_CHUNK_FAIL("obj.func = 5");
	LUA_GTEST_CHUNK_FAIL("obj.refPtr = CheckedOtherObject.new()");
	LUA_GTEST_CHUNK_FAIL("obj.rawPtr = 5");

	// the values are not changed
	EXPECT_EQ(object.vec, maVec3(1.0f, 2.0f, 3.0f));
	EXPECT_EQ(object.number, 7);
	EXPECT_TRUE(object.flag);
	EXPECT_EQ(object.str, "text");

	// the error tells the field and the types
	LUA_GTEST_CHUNK("ok, err = pcall(function() obj.number = 'abc' end) EXPECT_TRUE(not ok)");
	LUA_GTEST_CHUNK("EXPECT_TRUE(err:find('CheckedObject.number', 1, true) and err:find('expected number, got string', 1, true))");

	LUA_GTEST_CHUNK("obj.vec = Vector3D.new(4) obj.number = 8 obj.flag = false obj.str = 'new'");
	EXPECT_EQ(object.vec, maVec3(4.0f));
	EXPECT_EQ(object.number, 8);
	EXPECT_FALSE(object.flag);
	EXPECT_EQ(object.str, "new");

	// nil resets pointers and functions
	LUA_GTEST_CHUNK("ref = TestRefPtr.new() obj.refPtr = ref obj.rawPtr = ref obj.func = print");
	EXPECT_TRUE(object.refPtr);
	EXPECT_EQ(object.rawPtr, object.refPtr.Ptr());
	EXPECT_TRUE(object.func.IsValid());
	LUA_GTEST_CHUNK("obj.refPtr = nil obj.rawPtr = nil obj.func = nil");
	EXPECT_FALSE(object.refPtr);
	EXPECT_EQ(object.rawPtr, nullptr);
	EXPECT_FALSE(object.func.IsValid());
}

static int s_ignoredWriteWarnings = 0;
static void CountIgnoredWrites(ESpewType type, const char* msg)
{
	if (type == SPEW_WARNING && strstr(msg, "is ignored"))
		++s_ignoredWriteWarnings;
}

TEST(EQSCRIPT_TESTS, ShouldWarnAboutIgnoredWrite)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);
	state.RegisterClass<CheckedObject>();

	s_ignoredWriteWarnings = 0;
	SetSpewFunction(CountIgnoredWrites);

	// scripts continue, the warning is shown once per field
	LUA_GTEST_CHUNK("obj = CheckedObject.new() for i=1,3 do obj.unknownField = i end");
	EXPECT_EQ(s_ignoredWriteWarnings, 1);

	LUA_GTEST_CHUNK("obj.GetNumber = function() return 5 end EXPECT_EQ(obj:GetNumber(), 7)");
	EXPECT_EQ(s_ignoredWriteWarnings, 2);

	SetSpewFunction(nullptr);

	LUA_GTEST_CHUNK_FAIL("print(obj.unknownField)");
}

TEST(EQSCRIPT_TESTS, ShouldFailCallingMethodWithWrongSelf)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);
	state.RegisterClass<CheckedObject>();
	state.RegisterClass<CheckedOtherObject>();

	LUA_GTEST_CHUNK("EXPECT_EQ(CheckedObject.GetNumber(CheckedObject.new()), 7)");

	LUA_GTEST_CHUNK("ok, err = pcall(CheckedObject.GetNumber, CheckedOtherObject.new()) EXPECT_TRUE(not ok)");
	LUA_GTEST_CHUNK("EXPECT_TRUE(err:find('CheckedObject expected for self, got CheckedOtherObject', 1, true))");

	LUA_GTEST_CHUNK_FAIL("CheckedObject.GetNumber(Vector3D.new(0))");
	LUA_GTEST_CHUNK_FAIL("CheckedObject.GetNumber(io.stdout)");		// userdata of another library
	LUA_GTEST_CHUNK_FAIL("CheckedObject.GetNumber({})");
	LUA_GTEST_CHUNK_FAIL("CheckedObject.GetNumber('text')");
	LUA_GTEST_CHUNK_FAIL("CheckedObject.GetNumber(5)");
	LUA_GTEST_CHUNK_FAIL("CheckedObject.GetNumber(nil)");
	LUA_GTEST_CHUNK_FAIL("CheckedObject.GetNumber()");
}

static int64 TestFuncWithInteger(int64 value)
{
	return value;
}

TEST(EQSCRIPT_TESTS, FractionalNumberToInteger)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);
	state.SetGlobal("func", EQSCRIPT_CFUNC(TestFuncWithInteger));

	// the fraction is dropped as in C++
	LUA_GTEST_CHUNK("EXPECT_EQ(func(1.5), 1) EXPECT_EQ(func(-1.5), -1) EXPECT_EQ(func(0.9), 0)");
	LUA_GTEST_CHUNK("EXPECT_EQ(func(5.0), 5) EXPECT_EQ(func(5), 5) EXPECT_EQ(func(math.mininteger), math.mininteger)");

	LUA_GTEST_CHUNK_FAIL("func(1e30)");
	LUA_GTEST_CHUNK_FAIL("func(math.huge)");
	LUA_GTEST_CHUNK_FAIL("func(0 / 0)");
}

// every class is at a non-zero offset in the next one
struct OffsetPadding1 { virtual ~OffsetPadding1() = default; int padding[4]{ 1, 1, 1, 1 }; };
struct OffsetPadding2 { virtual ~OffsetPadding2() = default; int padding[8]{ 2, 2, 2, 2, 2, 2, 2, 2 }; };

struct OffsetBase
{
	int			GetValue() const { return value; }

	int			value{ 42 };
};

struct OffsetMiddle : public OffsetPadding1, public OffsetBase
{
	int			middleValue{ 43 };
};

struct OffsetDerived : public OffsetPadding2, public OffsetMiddle
{
};

EQSCRIPT_BIND_TYPE_NO_PARENT(OffsetBase, "OffsetBase", esl::BY_REF)
EQSCRIPT_TYPE_BEGIN(OffsetBase)
	EQSCRIPT_BIND_FUNC(GetValue)
	EQSCRIPT_BIND_VAR(value)
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_WITH_PARENT(OffsetMiddle, OffsetBase, "OffsetMiddle")
EQSCRIPT_TYPE_BEGIN(OffsetMiddle)
	EQSCRIPT_BIND_VAR(middleValue)
EQSCRIPT_TYPE_END

EQSCRIPT_BIND_TYPE_WITH_PARENT(OffsetDerived, OffsetMiddle, "OffsetDerived")
EQSCRIPT_TYPE_BEGIN(OffsetDerived)
	EQSCRIPT_BIND_CONSTRUCTOR()
EQSCRIPT_TYPE_END

static int TestFuncWithOffsetBase(const OffsetBase& object)
{
	return object.value;
}

TEST(EQSCRIPT_TESTS, OffsetsOfBaseClasses)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);
	state.RegisterClass<OffsetBase>();
	state.RegisterClass<OffsetMiddle>();
	state.RegisterClass<OffsetDerived>();
	state.SetGlobal("func", EQSCRIPT_CFUNC(TestFuncWithOffsetBase));

	LUA_GTEST_CHUNK("obj = OffsetDerived.new()");
	LUA_GTEST_CHUNK("EXPECT_EQ(obj.middleValue, 43)");
	LUA_GTEST_CHUNK("EXPECT_EQ(obj.value, 42)");
	LUA_GTEST_CHUNK("EXPECT_EQ(obj:GetValue(), 42)");
	LUA_GTEST_CHUNK("EXPECT_EQ(func(obj), 42)");

	LUA_GTEST_CHUNK("obj.value = 50 EXPECT_EQ(obj:GetValue(), 50)");
	EXPECT_EQ((*state.GetGlobal<OffsetBase*>("obj"))->value, 50);
	EXPECT_EQ((*state.GetGlobal<OffsetDerived*>("obj"))->value, 50);
}

TEST(EQSCRIPT_TESTS, LuaRefMoveReleasesOldValue)
{
	LuaStateTest stateTest;
	esl::ScriptState state(stateTest);

	LUA_GTEST_CHUNK("weak = setmetatable({}, { __mode = 'v' }) weak.value = {} strong = weak.value");
	esl::LuaTable ref = *state.GetGlobal<esl::LuaTable>("strong");
	LUA_GTEST_CHUNK("strong = nil");

	state.GCCollect();
	LUA_GTEST_CHUNK("EXPECT_TRUE(weak.value ~= nil)");

	ref = state.CreateTable();
	EXPECT_TRUE(ref.IsValid());

	state.GCCollect();
	LUA_GTEST_CHUNK("EXPECT_TRUE(weak.value == nil)");
}
