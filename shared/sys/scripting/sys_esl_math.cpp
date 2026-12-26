//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium core bindings
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "math/Random.h"

#include "scripting/esl.h"
#include "scripting/esl_luaref.h"
#include "scripting/esl_bind.h"

#include "sys_esl.h"
#include "sys_esl_math.h"

static void VecToStringImpl(const maIntVec2& v, char* dest, const int destSize)
{
	snprintf(dest, destSize, "{ x = %d, y = %d }", v.x, v.y);
}

static void VecToStringImpl(const maVec2& v, char* dest, const int destSize)
{
	snprintf(dest, destSize, "{ x = %g, y = %g }", v.x, v.y);
}

static void VecToStringImpl(const maVec3& v, char* dest, const int destSize)
{
	snprintf(dest, destSize, "{x = %g, y = %g, z = %g}", v.x, v.y, v.z);
}

static void VecToStringImpl(const maVec4& v, char* dest, const int destSize)
{
	snprintf(dest, destSize, "{x = %g, y = %g, z = %g, w = %g }", v.x, v.y, v.z, v.w);
}

static void VecToStringImpl(const maQuat& v, char* dest, const int destSize)
{
	snprintf(dest, destSize, "{x = %g, y = %g, z = %g, w = %g }", v.x, v.y, v.z, v.w);
}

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
			if (!valResult)
				state.ThrowError("op %d (lhs): %s", OpType, valResult.errorMessage.ToCString());
			lhs = *valResult;
		}

		if(rhsType == LUA_TNUMBER)
		{
			tmpRhs = lua_tonumber(state, opIdxB);
		}
		else
		{
			auto valResult = esl::runtime::GetValue<const T*, true, false>(state, opIdxB);
			if (!valResult)
				state.ThrowError("op %d (rhs): %s", OpType, valResult.errorMessage.ToCString());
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
	

//
// Vector2D
//
EQSCRIPT_TYPE_BEGIN( maIntVec2 )
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(int)
	EQSCRIPT_BIND_CONSTRUCTOR(int, int)
	EQSCRIPT_BIND_CONSTRUCTOR(const maIntVec2&)

	BIND_VECTOR_OPERATORS()
	EQSCRIPT_BIND_OP_TOSTRING(VecToStringImpl)

	EQSCRIPT_BIND_VAR(x)
	EQSCRIPT_BIND_VAR(y)

	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("sign", maSign, maIntVec2, (const maIntVec2&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("clamp", maClamp, maIntVec2, (const maIntVec2&, const maIntVec2&, const maIntVec2&))
EQSCRIPT_TYPE_END

//
// Vector2D
//

EQSCRIPT_TYPE_BEGIN( maVec2 )
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec2&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maIntVec2&)

	BIND_VECTOR_OPERATORS()
	EQSCRIPT_BIND_OP_TOSTRING(VecToStringImpl)

	EQSCRIPT_BIND_VAR(x)
	EQSCRIPT_BIND_VAR(y)

	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("lerp", maLerp, maVec2, (const maVec2&, const maVec2&, float))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("cerp", maCerp, maVec2, (const maVec2&, const maVec2&, const maVec2&, const maVec2&, float))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("sign", maSign, maVec2, (const maVec2&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("clamp",maClamp, maVec2, (const maVec2&, const maVec2&, const maVec2&))

	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("distance", maDistance, float, (const maVec2&, const maVec2&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("distanceSqr", maDistanceSqr, float, (const maVec2&, const maVec2&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("length", maLength, float, (const maVec2&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("lengthSqr", maLengthSqr, float, (const maVec2&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("dot", maDot, float, (const maVec2&, const maVec2&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("normalize", maNormalize, maVec2, (const maVec2&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("lineProjection", maLineProjection, float, (const maVec2&, const maVec2&, const maVec2&))
EQSCRIPT_TYPE_END

//
// Vector3D
//
EQSCRIPT_TYPE_BEGIN( maVec3 )
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec2&, float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, const maVec2&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&)

	BIND_VECTOR_OPERATORS()
	EQSCRIPT_BIND_OP_TOSTRING(VecToStringImpl)

	EQSCRIPT_BIND_FUNC(xy)
	EQSCRIPT_BIND_FUNC(yz)
	EQSCRIPT_BIND_FUNC(xz)

	EQSCRIPT_BIND_VAR(x)
	EQSCRIPT_BIND_VAR(y)
	EQSCRIPT_BIND_VAR(z)

	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("lerp", maLerp, maVec3, (const maVec3&, const maVec3&, float))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("cerp", maCerp, maVec3, (const maVec3&, const maVec3&, const maVec3&, const maVec3&, float))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("sign", maSign, maVec3, (const maVec3&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("clamp", maClamp, maVec3, (const maVec3&, const maVec3&, const maVec3&))

	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("distance", maDistance, float, (const maVec3&, const maVec3&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("distanceSqr", maDistanceSqr, float, (const maVec3&, const maVec3&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("length", maLength, float, (const maVec3&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("lengthSqr", maLengthSqr, float, (const maVec3&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("dot", maDot, float, (const maVec3&, const maVec3&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("normalize", maNormalize, maVec3, (const maVec3&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("lineProjection", maLineProjection, float, (const maVec3&, const maVec3&, const maVec3&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("cross", maCross, maVec3, (const maVec3&, const maVec3&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("reflect", maReflect, maVec3, (const maVec3&, const maVec3&))
EQSCRIPT_TYPE_END

//
// Vector4D
//
EQSCRIPT_TYPE_BEGIN( maVec4 )
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec2&, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, const maVec2&, float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, float, const maVec2&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec2&, const maVec2&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, float)
	EQSCRIPT_BIND_CONSTRUCTOR(float, const maVec3&)

	BIND_VECTOR_OPERATORS()
	EQSCRIPT_BIND_OP_TOSTRING(VecToStringImpl)

	EQSCRIPT_BIND_FUNC(xy)
	EQSCRIPT_BIND_FUNC(xz)
	EQSCRIPT_BIND_FUNC(xw)
	EQSCRIPT_BIND_FUNC(yz)
	EQSCRIPT_BIND_FUNC(yw)
	EQSCRIPT_BIND_FUNC(zw)

	EQSCRIPT_BIND_FUNC_OVERLOAD(xyz, const maVec3&, () const)
	EQSCRIPT_BIND_FUNC_OVERLOAD(yzw, const maVec3&, () const)

	EQSCRIPT_BIND_VAR(x)
	EQSCRIPT_BIND_VAR(y)
	EQSCRIPT_BIND_VAR(z)
	EQSCRIPT_BIND_VAR(w)

	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("lerp", maLerp, maVec4, (const maVec4&, const maVec4&, float))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("cerp", maCerp, maVec4, (const maVec4&, const maVec4&, const maVec4&, const maVec4&, float))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("sign", maSign, maVec4, (const maVec4&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("clamp", maClamp, maVec4, (const maVec4&, const maVec4&, const maVec4&))

	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("distance", maDistance, float, (const maVec4&, const maVec4&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("distanceSqr", maDistanceSqr, float, (const maVec4&, const maVec4&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("length", maLength, float, (const maVec4&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("lengthSqr", maLengthSqr, float, (const maVec4&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("dot", maDot, float, (const maVec4&, const maVec4&))
	EQSCRIPT_BIND_STATIC_FUNC_OVERLOAD("normalize", maNormalize, maVec4, (const maVec4&))
EQSCRIPT_TYPE_END

//
// MColor
//
EQSCRIPT_TYPE_BEGIN( maColor )
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(uint)
	EQSCRIPT_BIND_CONSTRUCTOR(float, float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec4&)

	EQSCRIPT_BIND_VAR(r)
	EQSCRIPT_BIND_VAR(g)
	EQSCRIPT_BIND_VAR(b)
	EQSCRIPT_BIND_VAR(a)
	EQSCRIPT_BIND_VAR(v)
EQSCRIPT_TYPE_END

//
// Quaternion
//
ESL_ENUM(EQuatRotationSequence);

EQSCRIPT_TYPE_BEGIN(maQuat)
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(float, float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec4&)
	EQSCRIPT_BIND_CONSTRUCTOR(float, const maVec3&)
	
	EQSCRIPT_BIND_OP(unm)
	EQSCRIPT_BIND_OP(add)
	EQSCRIPT_BIND_OP(sub)
	EQSCRIPT_BIND_OP(mul)

	EQSCRIPT_BIND_VAR(x)
	EQSCRIPT_BIND_VAR(y)
	EQSCRIPT_BIND_VAR(z)
	EQSCRIPT_BIND_VAR(w)

	EQSCRIPT_BIND_OP_TOSTRING(VecToStringImpl)

	EQSCRIPT_BIND_FUNC(asVector4D)

	EQSCRIPT_BIND_FUNC(normalize)
	EQSCRIPT_BIND_FUNC(fastNormalize)

	EQSCRIPT_BIND_FUNC(isValid)
EQSCRIPT_TYPE_END

EQSCRIPT_TYPE_BEGIN(maMat3)
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(
		float, float, float,
		float, float, float,
		float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, const maVec3&, const maVec3&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maQuat&)

	// matrix - matrix ops
	EQSCRIPT_BIND_OP(add)
	EQSCRIPT_BIND_OP(sub)
	EQSCRIPT_BIND_OP(mul)

	// negate
	EQSCRIPT_BIND_OP(unm)

	// inverse
	EQSCRIPT_BIND_OP(not)

	// members - row access
	EQSCRIPT_BIND_VAR(r1)
	EQSCRIPT_BIND_VAR(r2)
	EQSCRIPT_BIND_VAR(r3)

	// members - component access
	EQSCRIPT_BIND_VAR(m11)
	EQSCRIPT_BIND_VAR(m12)
	EQSCRIPT_BIND_VAR(m13)
	EQSCRIPT_BIND_VAR(m21)
	EQSCRIPT_BIND_VAR(m22)
	EQSCRIPT_BIND_VAR(m23)
	EQSCRIPT_BIND_VAR(m31)
	EQSCRIPT_BIND_VAR(m32)
	EQSCRIPT_BIND_VAR(m33)

	// operations
	EQSCRIPT_BIND_STATIC_FUNC("transformVec", +[](const maMat3& self, const maVec3& vec) { return maRotateVector(vec, self); })
	EQSCRIPT_BIND_STATIC_FUNC("transformVecInv", +[](const maMat3& self, const maVec3& vec) { return maRotateVector(vec, self); })
	EQSCRIPT_BIND_STATIC_FUNC("transposed", +[](const maMat3& self) { return maTranspose(self); })
	EQSCRIPT_BIND_STATIC_FUNC("eulersXYZ", maEulerMatrixXYZ)
	EQSCRIPT_BIND_STATIC_FUNC("eulersZXY", maEulerMatrixZXY)

	// common matrix generators
	EQSCRIPT_BIND_STATIC_FUNC("identity", +[]() {return identity3; })
	EQSCRIPT_BIND_STATIC_FUNC("rotationX", maRotateX3<float>)
	EQSCRIPT_BIND_STATIC_FUNC("rotationY", maRotateY3<float>)
	EQSCRIPT_BIND_STATIC_FUNC("rotationZ", maRotateZ3<float>)
	EQSCRIPT_BIND_STATIC_FUNC("rotationXYZ", +[](const maVec3& val) {return maRotateXYZ3(val.x, val.y, val.z); })
	EQSCRIPT_BIND_STATIC_FUNC("rotationZXY", +[](const maVec3& val) {return maRotateZXY3(val.x, val.y, val.z); })
EQSCRIPT_TYPE_END

EQSCRIPT_TYPE_BEGIN(maMat4)
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(
		float, float, float, float,
		float, float, float, float,
		float, float, float, float,
		float, float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec4&, const maVec4&, const maVec4&, const maVec4&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maQuat&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maMat3&)

	// matrix - matrix ops
	EQSCRIPT_BIND_OP(add)
	EQSCRIPT_BIND_OP(sub)
	EQSCRIPT_BIND_OP(mul)

	// negate
	EQSCRIPT_BIND_OP(unm)

	// inverse
	EQSCRIPT_BIND_OP(not)

	// members - row access
	EQSCRIPT_BIND_VAR(r1)
	EQSCRIPT_BIND_VAR(r2)
	EQSCRIPT_BIND_VAR(r3)
	EQSCRIPT_BIND_VAR(r4)

	// members - component access
	EQSCRIPT_BIND_VAR(m11)
	EQSCRIPT_BIND_VAR(m12)
	EQSCRIPT_BIND_VAR(m13)
	EQSCRIPT_BIND_VAR(m14)
	EQSCRIPT_BIND_VAR(m21)
	EQSCRIPT_BIND_VAR(m22)
	EQSCRIPT_BIND_VAR(m23)
	EQSCRIPT_BIND_VAR(m24)
	EQSCRIPT_BIND_VAR(m31)
	EQSCRIPT_BIND_VAR(m32)
	EQSCRIPT_BIND_VAR(m33)
	EQSCRIPT_BIND_VAR(m34)
	EQSCRIPT_BIND_VAR(m41)
	EQSCRIPT_BIND_VAR(m42)
	EQSCRIPT_BIND_VAR(m43)
	EQSCRIPT_BIND_VAR(m44)

	// getters
	EQSCRIPT_BIND_FUNC(getTranslationComponent)
	EQSCRIPT_BIND_FUNC(getRotationComponent)
	EQSCRIPT_BIND_FUNC(getTranslationComponentTransposed)
	EQSCRIPT_BIND_FUNC(getRotationComponentTransposed)
	EQSCRIPT_BIND_FUNC(setTranslation)
	EQSCRIPT_BIND_FUNC(setTranslationTransposed)

	// operations
	EQSCRIPT_BIND_STATIC_FUNC("transformVec", +[](const maMat4& self, const maVec3& vec) { return maTransformPoint(vec, self); })
	EQSCRIPT_BIND_STATIC_FUNC("transformVecInv", +[](const maMat4& self, const maVec3& vec) { return maTransformPoint(vec, self); })
	EQSCRIPT_BIND_STATIC_FUNC("transposed", +[](const maMat4& self) { return maTranspose(self); })
	EQSCRIPT_BIND_STATIC_FUNC("eulersXYZ", +[](const maMat4& self) { return maEulerMatrixXYZ(self.getRotationComponent()); })
	EQSCRIPT_BIND_STATIC_FUNC("eulersZXY", +[](const maMat4& self) { return maEulerMatrixZXY(self.getRotationComponent()); })

	// common matrix generators
	EQSCRIPT_BIND_STATIC_FUNC("identity", +[]() {return identity4; })
	EQSCRIPT_BIND_STATIC_FUNC("rotationX", maRotateX4<float>)
	EQSCRIPT_BIND_STATIC_FUNC("rotationY", maRotateY4<float>)
	EQSCRIPT_BIND_STATIC_FUNC("rotationZ", maRotateZ4<float>)
	EQSCRIPT_BIND_STATIC_FUNC("translate", +[](const maVec3& val) { return maTranslate(val); })
	EQSCRIPT_BIND_STATIC_FUNC("rotationXYZ", +[](const maVec3& val) { return maRotateXYZ4(val.x, val.y, val.z); })
	EQSCRIPT_BIND_STATIC_FUNC("rotationZXY", +[](const maVec3& val) { return maRotateZXY4(val.x, val.y, val.z); })
EQSCRIPT_TYPE_END

EQSCRIPT_TYPE_BEGIN(maTransform)
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, const maQuat&, const maVec3&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, const maVec3&, const maVec3&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maMat4&)

	EQSCRIPT_BIND_VAR(t)
	EQSCRIPT_BIND_VAR(r)
	EQSCRIPT_BIND_VAR(s)

	EQSCRIPT_BIND_FUNC(forward)
	EQSCRIPT_BIND_FUNC(right)
	EQSCRIPT_BIND_FUNC(up)

	EQSCRIPT_BIND_FUNC(toMatrix)

	EQSCRIPT_BIND_STATIC_FUNC("inverse", +[](const maTransform& self) { return maInverse(self); })
	EQSCRIPT_BIND_STATIC_FUNC("rotateVector", +[](const maTransform& self, const maVec3& vec) { return maRotateVector(vec, self); })
	EQSCRIPT_BIND_STATIC_FUNC("transformPoint", +[](const maTransform& self, const maVec3& vec) { return maTransformPoint(vec, self); })
	EQSCRIPT_BIND_STATIC_FUNC("transformPointInverse", +[](const maTransform& self, const maVec3& vec) { return maTransformPointInverse(vec, self); })
EQSCRIPT_TYPE_END

//
// Plane
//
EQSCRIPT_TYPE_BEGIN( maPlane )
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(float, float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, float )
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, const maVec3&, const maVec3&)
	
	EQSCRIPT_BIND_FUNC( Distance )
	EQSCRIPT_BIND_STATIC_FUNC("GetIntersectionWithRay", +[](const esl::ScriptState& state, const maPlane& self, const maVec3& rayStart, const maVec3& rayDir) -> esl::Any<3> {
		maVec3 isectPos;
		float dist;
		const bool result = self.GetIntersectionWithRay(rayStart, rayDir, isectPos, dist);
		state.PushValue(result);
		state.PushValue(isectPos);
		state.PushValue(dist);
		return {};
	})
	EQSCRIPT_BIND_STATIC_FUNC("GetIntersectionLine", +[](const esl::ScriptState& state, const maPlane& self, const maVec3& lineBegin, const maVec3& lineEnd) -> esl::Any<3> {
		maVec3 isectPos;
		float fract;
		const bool result = self.GetIntersectionWithLine(lineBegin, lineEnd, isectPos, fract);
		state.PushValue(result);
		state.PushValue(isectPos);
		state.PushValue(fract);
		return {};
	})
		
	EQSCRIPT_BIND_VAR( normal )
	EQSCRIPT_BIND_VAR( offset )
EQSCRIPT_TYPE_END

//
// BoundingBox
//
EQSCRIPT_TYPE_BEGIN( maBox )
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_VAR(minPoint)
	EQSCRIPT_BIND_VAR(maxPoint)

	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(float, float, float, float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec3&, const maVec3&)

	EQSCRIPT_BIND_FUNC(Reset)

	EQSCRIPT_BIND_FUNC(AddVertex)

	EQSCRIPT_BIND_FUNC(Fix)
	EQSCRIPT_BIND_FUNC(Merge)
	EQSCRIPT_BIND_FUNC_OVERLOAD(Expand, void, (const maVec3&))

	EQSCRIPT_BIND_FUNC(IsValid)
	EQSCRIPT_BIND_FUNC(Contains)

	EQSCRIPT_BIND_FUNC(FullyInside)
	EQSCRIPT_BIND_FUNC(Intersects)
	EQSCRIPT_BIND_STATIC_FUNC("IntersectsRay", +[](const esl::ScriptState& state, const maBox& self, const maVec3& rayStart, const maVec3& rayDir) -> esl::Any<3> {
		float tnear;
		float tfar;
		const bool result = self.IntersectsRay(rayStart, rayDir, tnear, tfar);
		state.PushValue(result);
		state.PushValue(tnear);
		state.PushValue(tfar);
		return {};
	})
	EQSCRIPT_BIND_FUNC(IntersectsSphere)

	EQSCRIPT_BIND_FUNC(GetCenter)
	EQSCRIPT_BIND_FUNC(GetSize)
	EQSCRIPT_BIND_FUNC(ClampPoint)

	EQSCRIPT_BIND_FUNC(GetVertex)
EQSCRIPT_TYPE_END


//
// Rectangle
//
EQSCRIPT_TYPE_BEGIN( maRect )
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_VAR(leftTop)
	EQSCRIPT_BIND_VAR(rightBottom)

	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(const maRect&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maIntRect&)
	EQSCRIPT_BIND_CONSTRUCTOR(float, float, float, float)
	EQSCRIPT_BIND_CONSTRUCTOR(const maVec2&, const maVec2&)

	EQSCRIPT_BIND_FUNC(AddVertex)

	EQSCRIPT_BIND_FUNC(IsValid)
	EQSCRIPT_BIND_FUNC(Reset)
	EQSCRIPT_BIND_FUNC(Fix)
	EQSCRIPT_BIND_FUNC_OVERLOAD(Expand, void, (const maVec2&))

	EQSCRIPT_BIND_FUNC(GetLeftTop)
	EQSCRIPT_BIND_FUNC(GetRightBottom)
	EQSCRIPT_BIND_FUNC(GetLeftBottom)
	EQSCRIPT_BIND_FUNC(GetRightTop)

	EQSCRIPT_BIND_FUNC(GetCenter)
	EQSCRIPT_BIND_FUNC(GetSize)

	EQSCRIPT_BIND_FUNC(GetVertex)

	EQSCRIPT_BIND_FUNC(GetTopVertical)
	EQSCRIPT_BIND_FUNC(GetBottomVertical)
	EQSCRIPT_BIND_FUNC(GetLeftHorizontal)
	EQSCRIPT_BIND_FUNC(GetRightHorizontal)

	EQSCRIPT_BIND_FUNC(ClampPointInRectangle)
	EQSCRIPT_BIND_FUNC(GetRectangleIntersectionDiff)

	EQSCRIPT_BIND_FUNC(Contains)
	EQSCRIPT_BIND_FUNC(FullyInside)
	EQSCRIPT_BIND_FUNC(Intersects)
	EQSCRIPT_BIND_STATIC_FUNC("IntersectsRay", +[](const esl::ScriptState& state, const maRect& self, const maVec2& rayStart, const maVec2& rayDir) -> esl::Any<3> {
		float tnear;
		float tfar;
		const bool result = self.IntersectsRay(rayStart, rayDir, tnear, tfar);
		state.PushValue(result);
		state.PushValue(tnear);
		state.PushValue(tfar);
		return {};
	})
	EQSCRIPT_BIND_FUNC(IntersectsSphere)

	EQSCRIPT_BIND_FUNC(FlipX)
	EQSCRIPT_BIND_FUNC(FlipY)
EQSCRIPT_TYPE_END

//
// IRectangle
//
EQSCRIPT_TYPE_BEGIN( maIntRect )
	EQSCRIPT_CLONE_FUNC()
	EQSCRIPT_BIND_VAR(leftTop)
	EQSCRIPT_BIND_VAR(rightBottom)

	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_CONSTRUCTOR(const maIntRect&)
	EQSCRIPT_BIND_CONSTRUCTOR(const maRect&)
	EQSCRIPT_BIND_CONSTRUCTOR(int, int, int, int)
	EQSCRIPT_BIND_CONSTRUCTOR(const maIntVec2&, const maIntVec2&)

	EQSCRIPT_BIND_FUNC(AddVertex)

	EQSCRIPT_BIND_FUNC(IsValid)
	EQSCRIPT_BIND_FUNC(Reset)
	EQSCRIPT_BIND_FUNC(Fix)
	EQSCRIPT_BIND_FUNC_OVERLOAD(Expand, void, (const maIntVec2&))

	EQSCRIPT_BIND_FUNC(GetLeftTop)
	EQSCRIPT_BIND_FUNC(GetRightBottom)
	EQSCRIPT_BIND_FUNC(GetLeftBottom)
	EQSCRIPT_BIND_FUNC(GetRightTop)

	EQSCRIPT_BIND_FUNC(GetCenter)
	EQSCRIPT_BIND_FUNC(GetSize)

	EQSCRIPT_BIND_FUNC(GetVertex)

	EQSCRIPT_BIND_FUNC(GetTopVertical)
	EQSCRIPT_BIND_FUNC(GetBottomVertical)
	EQSCRIPT_BIND_FUNC(GetLeftHorizontal)
	EQSCRIPT_BIND_FUNC(GetRightHorizontal)

	EQSCRIPT_BIND_FUNC(ClampPointInRectangle)
	EQSCRIPT_BIND_FUNC(GetRectangleIntersectionDiff)

	EQSCRIPT_BIND_FUNC(Contains)
	EQSCRIPT_BIND_FUNC(FullyInside)
	EQSCRIPT_BIND_FUNC(Intersects)

	EQSCRIPT_BIND_FUNC(FlipX)
	EQSCRIPT_BIND_FUNC(FlipY)
EQSCRIPT_TYPE_END

EQSCRIPT_TYPE_BEGIN(CPseudoRandomGenerator)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_FUNC(Regenerate)

	EQSCRIPT_BIND_FUNC(SetSeed)
	EQSCRIPT_BIND_FUNC(RandomInt)
	EQSCRIPT_BIND_FUNC(RandomFloat)
EQSCRIPT_TYPE_END

EQSCRIPT_TYPE_BEGIN(CUniformRandomStream)
	EQSCRIPT_BIND_CONSTRUCTOR()
	EQSCRIPT_BIND_FUNC(SetSeed)
	EQSCRIPT_BIND_FUNC(RandomInt)
	EQSCRIPT_BIND_FUNC(RandomFloat)
EQSCRIPT_TYPE_END

//---------------------------------------------------------------------------------------
// Vector math
//---------------------------------------------------------------------------------------

static maQuat qconjugate(const maQuat& quat) 
{
	return !quat;
}

static maVec4 qaxisAngle(const maQuat& q)
{
	maVec3 axis;
	float angle;
	maAxisAngle(q, axis, angle);
	return maVec4(axis, angle);
}

static maQuat quatIdentity()
{
	return qidentity;
}

static esl::Any<2> L_AngleVectors(const esl::ScriptState& state, const maVec3& v)
{
	maVec3 forward, right, up;
	maAngleVectors(v, forward, right, up);

	state.PushValue(forward);
	state.PushValue(right);
	state.PushValue(up);
	return {};
};

bool eslSysMathInit(const esl::ScriptState& state)
{
	LUA_SET_GLOBAL_CONST(state, QuatRot_zyx);
	LUA_SET_GLOBAL_CONST(state, QuatRot_zxy);
	LUA_SET_GLOBAL_CONST(state, QuatRot_yxz);
	LUA_SET_GLOBAL_CONST(state, QuatRot_yzx);
	LUA_SET_GLOBAL_CONST(state, QuatRot_xyz);
	LUA_SET_GLOBAL_CONST(state, QuatRot_xzy);

	state.RegisterClass<maVec2>();
	state.RegisterClass<maIntVec2>();
	state.RegisterClass<maVec3>();
	state.RegisterClass<maVec4>();
	state.RegisterClass<maColor>();
	state.RegisterClass<maMat3>();
	state.RegisterClass<maMat4>();
	state.RegisterClass<maTransform>();
	state.RegisterClass<maPlane>();
	state.RegisterClass<maQuat>();
	state.RegisterClass<maBox>();
	state.RegisterClass<maRect>();
	state.RegisterClass<maIntRect>();
	state.RegisterClass<CPseudoRandomGenerator>();
	state.RegisterClass<CUniformRandomStream>();

	// FLOAT
	state.SetGlobal("f_fract", EQSCRIPT_CFUNC(maFract));
	state.SetGlobal("f_lerp", EQSCRIPT_CFUNC_OVERLOAD(maLerp, float, (float, float, float)));
	state.SetGlobal("f_cerp", EQSCRIPT_CFUNC_OVERLOAD(maCerp, float, (float, float, float, float, float)));
	state.SetGlobal("f_sign", EQSCRIPT_CFUNC_OVERLOAD(maSign, float, (float)));

	// Quaternion
	state.SetGlobal("qinverse", EQSCRIPT_CFUNC_OVERLOAD(maInverse, maQuat, (const maQuat&)));
	state.SetGlobal("qconjugate", EQSCRIPT_CFUNC(qconjugate));
	state.SetGlobal("qslerp", EQSCRIPT_CFUNC_OVERLOAD(maSlerp, maQuat, (const maQuat&, const maQuat&, float)));
	state.SetGlobal("qscerp", EQSCRIPT_CFUNC(maScerp));
	state.SetGlobal("qlength", EQSCRIPT_CFUNC_OVERLOAD(maLength, float, (const maQuat&)));
	state.SetGlobal("qeulersSel", EQSCRIPT_CFUNC(maQuaternionToEulers));
	state.SetGlobal("qeulers", EQSCRIPT_CFUNC(maEulersXYZ));
	state.SetGlobal("qrenormalize", EQSCRIPT_CFUNC(maRenormalize));
	state.SetGlobal("qaxisAngle", EQSCRIPT_CFUNC(qaxisAngle));
	state.SetGlobal("qcompare", EQSCRIPT_CFUNC_OVERLOAD(maSimilar, bool, (const maQuat&, const maQuat&, const float)));
	state.SetGlobal("qrotateVector", EQSCRIPT_CFUNC_OVERLOAD(maRotateVector, maVec3, (const maVec3&, const maQuat&)));
	state.SetGlobal("qidentity", EQSCRIPT_CFUNC(quatIdentity));
	state.SetGlobal("qrotateX", EQSCRIPT_CFUNC_OVERLOAD(maRotateX, maQuat, (float)));
	state.SetGlobal("qrotateY", EQSCRIPT_CFUNC_OVERLOAD(maRotateY, maQuat, (float)));
	state.SetGlobal("qrotateZ", EQSCRIPT_CFUNC_OVERLOAD(maRotateZ, maQuat, (float)));
	state.SetGlobal("qrotateXY", EQSCRIPT_CFUNC_OVERLOAD(maRotateXY, maQuat, (float, float)));
	state.SetGlobal("qrotateXYZ", EQSCRIPT_CFUNC_OVERLOAD(maRotateXYZ, maQuat, (float, float, float)));
	state.SetGlobal("qrotateZXY", EQSCRIPT_CFUNC_OVERLOAD(maRotateZXY, maQuat, (float, float, float)));
	state.SetGlobal("qlookAt", EQSCRIPT_CFUNC(maLookAt));

	state.SetGlobal("AngleVectors", EQSCRIPT_CFUNC(L_AngleVectors));
	state.SetGlobal("VectorAngles", EQSCRIPT_CFUNC(maVectorAngles));

	return true;
}


