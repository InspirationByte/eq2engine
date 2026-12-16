//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Quaternion inline operations: small and frequent, the calls cost
//				more than the math in the builds without link time code generation
//////////////////////////////////////////////////////////////////////////////////

inline void Quaternion::operator += (const Quaternion &v)
{
	x += v.x;
	y += v.y;
	z += v.z;
	w += v.w;
}

inline void Quaternion::operator -= (const Quaternion &v)
{
	x -= v.x;
	y -= v.y;
	z -= v.z;
	w -= v.w;
}

inline void Quaternion::operator *= (const float s)
{
	x *= s;
	y *= s;
	z *= s;
	w *= s;
}

inline void Quaternion::operator /= (const float d)
{
	const float invD = 1.0f / d;
	x *= invD;
	y *= invD;
	z *= invD;
	w *= invD;
}

inline Vector4D& Quaternion::asVector4D() const
{
	return *(Vector4D*)this;
}

inline Quaternion operator ! (const Quaternion &q)
{
	// conjugate
	return Quaternion(q.w, -q.x, -q.y, -q.z);
}

inline Quaternion operator + (const Quaternion &u, const Quaternion &v)
{
	return Quaternion(u.w + v.w, u.x + v.x, u.y + v.y, u.z + v.z);
}

inline Quaternion operator - (const Quaternion &u, const Quaternion &v)
{
	return Quaternion(u.w - v.w, u.x - v.x, u.y - v.y, u.z - v.z);
}

inline Quaternion operator - (const Quaternion &v)
{
	return Quaternion(-v.w, -v.x, -v.y, -v.z);
}

inline Quaternion operator * (const Quaternion& u, const Quaternion& v)
{
	const Vector4D& q1 = v.asVector4D();
	const Vector4D& q2 = u.asVector4D();

	const Vector3D im = q1.w * q2.xyz()
					  + q2.w * q1.xyz()
					  + maCross(q1.xyz(), q2.xyz());

	// w1 * w2 - dot(v1, v2): the same bits as the dot product with (-1, -1, -1, 1) without its multiplications
	const float re = q1.w * q2.w - (q1.x * q2.x + q1.y * q2.y + q1.z * q2.z);
	return Quaternion(re, im.x, im.y, im.z);
}

inline Quaternion operator * (const float scalar, const Quaternion &v)
{
	return Quaternion(v.w * scalar, v.x * scalar, v.y * scalar, v.z * scalar);
}

inline Quaternion operator * (const Vector3D& v, const Quaternion &q)
{
	return Quaternion(- v.x * q.x - v.y * q.y - v.z * q.z,	// w
						v.x * q.w + v.y * q.z - v.z * q.y,	// x
						v.y * q.w + v.z * q.x - v.x * q.z,	// y
						v.z * q.w + v.x * q.y - v.y * q.x);	// z
}

inline Quaternion operator * (const Quaternion &v, const float s)
{
	return Quaternion(v.w * s, v.x * s, v.y * s, v.z * s);
}

inline Quaternion operator / (const Quaternion &v, const float d)
{
	const float invD = 1.0f / d;
	return Quaternion(v.w * invD, v.x * invD, v.y * invD, v.z * invD);
}

inline float maLength(const Quaternion &q)
{
	return maSqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
}

// vector rotation
inline Vector3D maRotateVector(const Vector3D& v, const Quaternion& q)
{
	const Vector3D& u = -q.asVector4D().xyz();
	const float s = q.w;
	return 2.0f * maDot(u, v) * u
		   + (maSqr(s) - maDot(u, u)) * v
		   + 2.0f * s * maCross(u, v);
}
