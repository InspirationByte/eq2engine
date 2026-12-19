//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium core bindings
//////////////////////////////////////////////////////////////////////////////////

#pragma once

class CPseudoRandomGenerator;
class CUniformRandomStream;

EQSCRIPT_BIND_TYPE_NO_PARENT(maIntVec2, "IVector2D", esl::BY_VALUE)
EQSCRIPT_BIND_TYPE_NO_PARENT(maVec2, "Vector2D", esl::BY_VALUE)
EQSCRIPT_BIND_TYPE_NO_PARENT(maVec3, "Vector3D", esl::BY_VALUE)
EQSCRIPT_BIND_TYPE_NO_PARENT(maVec4, "Vector4D", esl::BY_VALUE)
EQSCRIPT_BIND_TYPE_NO_PARENT(maColor, "MColor", esl::BY_VALUE)

EQSCRIPT_BIND_TYPE_NO_PARENT(maQuat, "Quaternion", esl::BY_VALUE)

EQSCRIPT_BIND_TYPE_NO_PARENT(maMat4, "Matrix4x4", esl::BY_VALUE)
EQSCRIPT_BIND_TYPE_NO_PARENT(maMat3, "Matrix3x3", esl::BY_VALUE)
EQSCRIPT_BIND_TYPE_NO_PARENT(maTransform, "Transform3D", esl::BY_VALUE)

EQSCRIPT_BIND_TYPE_NO_PARENT(maPlane, "Plane", esl::BY_VALUE)
EQSCRIPT_BIND_TYPE_NO_PARENT(maRect, "Rectangle", esl::BY_VALUE)
EQSCRIPT_BIND_TYPE_NO_PARENT(maIntRect, "IRectangle", esl::BY_VALUE)
EQSCRIPT_BIND_TYPE_NO_PARENT(maBox, "BoundingBox", esl::BY_VALUE)

EQSCRIPT_BIND_TYPE_NO_PARENT(CPseudoRandomGenerator, "PseudoRandomGenerator", esl::BY_REF)
EQSCRIPT_BIND_TYPE_NO_PARENT(CUniformRandomStream, "UniformRandomGenerator", esl::BY_REF)

bool eslSysMathInit(const esl::ScriptState& state);