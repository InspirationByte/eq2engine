//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Quaternion inline operations: small and frequent, the calls cost
//				more than the math in the builds without link time code generation
//////////////////////////////////////////////////////////////////////////////////

inline void maQuat::operator += (const maQuat &v)
{
	x += v.x;
	y += v.y;
	z += v.z;
	w += v.w;
}

inline void maQuat::operator -= (const maQuat &v)
{
	x -= v.x;
	y -= v.y;
	z -= v.z;
	w -= v.w;
}

inline void maQuat::operator *= (const float s)
{
	x *= s;
	y *= s;
	z *= s;
	w *= s;
}

inline void maQuat::operator /= (const float d)
{
	const float invD = 1.0f / d;
	x *= invD;
	y *= invD;
	z *= invD;
	w *= invD;
}

inline maVec4& maQuat::asVector4D() const
{
	return *(maVec4*)this;
}

inline maQuat operator ! (const maQuat &q)
{
	// conjugate
	return maQuat(q.w, -q.x, -q.y, -q.z);
}

inline maQuat operator + (const maQuat &u, const maQuat &v)
{
	return maQuat(u.w + v.w, u.x + v.x, u.y + v.y, u.z + v.z);
}

inline maQuat operator - (const maQuat &u, const maQuat &v)
{
	return maQuat(u.w - v.w, u.x - v.x, u.y - v.y, u.z - v.z);
}

inline maQuat operator - (const maQuat &v)
{
	return maQuat(-v.w, -v.x, -v.y, -v.z);
}

inline maQuat operator * (const maQuat& u, const maQuat& v)
{
	const maVec4& q1 = v.asVector4D();
	const maVec4& q2 = u.asVector4D();

	const maVec3 im = q1.w * q2.xyz()
					  + q2.w * q1.xyz()
					  + maCross(q1.xyz(), q2.xyz());

	// w1 * w2 - dot(v1, v2): the same bits as the dot product with (-1, -1, -1, 1) without its multiplications
	const float re = q1.w * q2.w - (q1.x * q2.x + q1.y * q2.y + q1.z * q2.z);
	return maQuat(re, im.x, im.y, im.z);
}

inline maQuat operator * (const float scalar, const maQuat &v)
{
	return maQuat(v.w * scalar, v.x * scalar, v.y * scalar, v.z * scalar);
}

inline maQuat operator * (const maVec3& v, const maQuat &q)
{
	return maQuat(- v.x * q.x - v.y * q.y - v.z * q.z,	// w
						v.x * q.w + v.y * q.z - v.z * q.y,	// x
						v.y * q.w + v.z * q.x - v.x * q.z,	// y
						v.z * q.w + v.x * q.y - v.y * q.x);	// z
}

inline maQuat operator * (const maQuat &v, const float s)
{
	return maQuat(v.w * s, v.x * s, v.y * s, v.z * s);
}

inline maQuat operator / (const maQuat &v, const float d)
{
	const float invD = 1.0f / d;
	return maQuat(v.w * invD, v.x * invD, v.y * invD, v.z * invD);
}

inline float maLength(const maQuat &q)
{
	return maSqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
}

// vector rotation
inline maVec3 maRotateVector(const maVec3& v, const maQuat& q)
{
	const maVec3& u = -q.asVector4D().xyz();
	const float s = q.w;
	return 2.0f * maDot(u, v) * u
		   + (maSqr(s) - maDot(u, u)) * v
		   + 2.0f * s * maCross(u, v);
}
