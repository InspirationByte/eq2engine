//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Quaternion math class
//////////////////////////////////////////////////////////////////////////////////

#pragma once

//--------------------------------------------------------
// Note: 
//--------------------------------------------------------
// return values of res[] depends on rotSeq.
// i.e.
// for rotSeq zyx, 
// x = res[0], y = res[1], z = res[2]
// for rotSeq xyz
// z = res[0], y = res[1], x = res[2]
// ...
enum EQuatRotationSequence
{
	QuatRot_zyx,
	QuatRot_zxy,
	QuatRot_yxz,
	QuatRot_yzx,
	QuatRot_xyz,
	QuatRot_xzy,
};

struct maQuat
{
	float x,y,z,w;

	maQuat() {}
	maQuat(const float iw, const float ix, const float iy, const float iz) 
		: w(iw), x(ix),y(iy),z(iz)
	{
	}

	maQuat(const maMat3& m);
	maQuat(const maVec4& v);
	maQuat(const float a, const maVec3& axis);

	operator float *() const { return (float *) &x; }

	maVec4& asVector4D() const;

	void operator += (const maQuat &v);
	void operator -= (const maQuat &v);
	void operator *= (const float s);
	void operator /= (const float d);

	void normalize();
	void fastNormalize();

	bool isValid() const;
};

inline maQuat operator + (const maQuat &u, const maQuat &v);
inline maQuat operator - (const maQuat &u, const maQuat &v);
inline maQuat operator - (const maQuat &v);
inline maQuat operator * (const maQuat &u, const maQuat &v);
inline maQuat operator * (float scalar, const maQuat &v);
inline maQuat operator * (const maQuat &v, const float scalar);
inline maQuat operator / (const maQuat &v, const float dividend);
inline maQuat operator * (const maVec3& v, const maQuat& q);
inline maQuat operator ! (const maQuat &q);

// ------------------------------------------------------------------------------

// constructs quaternion with rotation around X axis
maQuat		maRotateX(float angle);

// constructs quaternion with rotation around Y axis
maQuat		maRotateY(float angle);

// constructs quaternion with rotation around Z axis
maQuat		maRotateZ(float angle);

// constructs quaternion with rotation in X-Y order
maQuat		maRotateXY(float x, float y);

// constructs quaternion with rotation in X-Y-Z order
maQuat		maRotateXYZ(float x, float y, float z);

// constructs quaternion with rotation in Z-X-Y order
maQuat		maRotateZXY(float x, float y, float z);

// interpolates quaternion
maQuat		maSlerp(const maQuat &q0, const maQuat &q1, const float t);
maQuat		maScerp(const maQuat &q0, const maQuat &q1, const maQuat &q2, const maQuat &q3, const float t);

// finds inverse of quaternion
maQuat		maInverse(const maQuat& q);

// makes look at quaternion
maQuat		maLookAt(const maVec3& forward, const maVec3& up);

// length of quaternion
inline float	maLength(const maQuat &q);

// returns euler angles of quaternion
maVec3		maEulersXYZ(const maQuat &q);

// stores euler angles of quaternion to res
maVec3		maQuaternionToEulers(const maQuat& q, EQuatRotationSequence seq);

// recalculates w comp
void			maRenormalize(maQuat& q);

// axis angle of quaternion
void			maAxisAngle(const maQuat& q, maVec3& axis, float& angle);

// compares quaternion with epsilon
bool			maSimilar(const maQuat& u, const maQuat& v, const float eps);

// vector rotation
inline maVec3	maRotateVector( const maVec3& p, const maQuat& q );

static const maQuat qidentity = maQuat(1.0f, 0.0f, 0.0f, 0.0f);
