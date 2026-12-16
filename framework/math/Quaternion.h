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

struct Quaternion
{
	float x,y,z,w;

	Quaternion() {}
	Quaternion(const float iw, const float ix, const float iy, const float iz) 
		: w(iw), x(ix),y(iy),z(iz)
	{
	}

	Quaternion(const Matrix3x3& m);
	Quaternion(const Vector4D& v);
	Quaternion(const float a, const Vector3D& axis);

	operator float *() const { return (float *) &x; }

	Vector4D& asVector4D() const;

	void operator += (const Quaternion &v);
	void operator -= (const Quaternion &v);
	void operator *= (const float s);
	void operator /= (const float d);

	void normalize();
	void fastNormalize();

	bool isValid() const;
};

inline Quaternion operator + (const Quaternion &u, const Quaternion &v);
inline Quaternion operator - (const Quaternion &u, const Quaternion &v);
inline Quaternion operator - (const Quaternion &v);
inline Quaternion operator * (const Quaternion &u, const Quaternion &v);
inline Quaternion operator * (float scalar, const Quaternion &v);
inline Quaternion operator * (const Quaternion &v, const float scalar);
inline Quaternion operator / (const Quaternion &v, const float dividend);
inline Quaternion operator * (const Vector3D& v, const Quaternion& q);
inline Quaternion operator ! (const Quaternion &q);

// ------------------------------------------------------------------------------

// constructs quaternion with rotation around X axis
Quaternion		maRotateX(float angle);

// constructs quaternion with rotation around Y axis
Quaternion		maRotateY(float angle);

// constructs quaternion with rotation around Z axis
Quaternion		maRotateZ(float angle);

// constructs quaternion with rotation in X-Y order
Quaternion		maRotateXY(float x, float y);

// constructs quaternion with rotation in X-Y-Z order
Quaternion		maRotateXYZ(float x, float y, float z);

// constructs quaternion with rotation in Z-X-Y order
Quaternion		maRotateZXY(float x, float y, float z);

// interpolates quaternion
Quaternion		maSlerp(const Quaternion &q0, const Quaternion &q1, const float t);
Quaternion		maScerp(const Quaternion &q0, const Quaternion &q1, const Quaternion &q2, const Quaternion &q3, const float t);

// finds inverse of quaternion
Quaternion		maInverse(const Quaternion& q);

// makes look at quaternion
Quaternion		maLookAt(const Vector3D& forward, const Vector3D& up);

// length of quaternion
inline float	maLength(const Quaternion &q);

// returns euler angles of quaternion
Vector3D		maEulersXYZ(const Quaternion &q);

// stores euler angles of quaternion to res
Vector3D		maQuaternionToEulers(const Quaternion& q, EQuatRotationSequence seq);

// recalculates w comp
void			maRenormalize(Quaternion& q);

// axis angle of quaternion
void			maAxisAngle(const Quaternion& q, Vector3D& axis, float& angle);

// compares quaternion with epsilon
bool			maSimilar(const Quaternion& u, const Quaternion& v, const float eps);

// vector rotation
inline Vector3D	maRotateVector( const Vector3D& p, const Quaternion& q );

static const Quaternion qidentity = Quaternion(1.0f, 0.0f, 0.0f, 0.0f);
