//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Inline code for conversion of matrices and vectors
//////////////////////////////////////////////////////////////////////////////////

#pragma once

// Bullet headers
///Math library & Utils
#include <LinearMath/btTransform.h>

///< converts Equilibrium units to Bullet units
///< input: any typed value with standard operators
#define EQ2BULLET(x) x

///< converts bullet physics units to Equilibrium units
///< input: any typed value with standard operators
#define BULLET2EQ(x) x

namespace EqBulletUtils
{
inline void ConvertDKToBulletVectors(btVector3& out, const maVec3 &v)
{
	out.setValue(v[0], v[1], v[2]);
}

inline void ConvertBulletToDKVectors(maVec3& out, const btVector3 &v)
{
	out.x = v.m_floats[0];
	out.y = v.m_floats[1];
	out.z = v.m_floats[2];
}

inline void ConvertPositionToBullet(btVector3& out, const maVec3 &v)
{
	out.setValue(EQ2BULLET(v[0]), EQ2BULLET(v[1]), EQ2BULLET(v[2]));
}

inline void ConvertPositionToEq(maVec3& out, const btVector3 &v)
{
	out.x = BULLET2EQ(v.m_floats[0]);
	out.y = BULLET2EQ(v.m_floats[1]);
	out.z = BULLET2EQ(v.m_floats[2]);
}

inline void ConvertMatrix4ToBullet(btTransform& out, const maMat4 &matrix)
{
	out.setFromOpenGLMatrix(matrix);
}

inline void ConvertMatrix4ToEq(maMat4& out, const btTransform &transform)
{
	transform.getOpenGLMatrix((float*)&out);
}

inline void ConvertQuaternionToBullet(btQuaternion& out, const maQuat &quat)
{
	out.setValue(quat.x,quat.y,quat.z,quat.w);
}

inline void ConvertQuaternionToEq(maQuat& out, const btQuaternion &quat)
{
	out.w = quat.getW();
	out.x = quat.getX();
	out.y = quat.getY();
	out.z = quat.getZ();
}

}
