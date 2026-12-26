//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Vector math base - inline
//////////////////////////////////////////////////////////////////////////////////

#ifndef VECTOR_INLINE_H
#define VECTOR_INLINE_H

#include "Vector.h"
#include "stdlib.h"		// for strtol

/* --------------------------------------------------------------------------------- */

template <class T>
template <class T2>
inline void TVec2D<T>::operator += (const T2 s)
{
	x += s;
	y += s;
}

template <class T>
template <class T2>
inline void TVec2D<T>::operator += (const TVec2D<T2> &v)
{
	x += v.x;
	y += v.y;
}

template <class T>
template <class T2>
inline void TVec2D<T>::operator -= (const T2 s)
{
	x -= s;
	y -= s;
}

template <class T>
template <class T2>
inline void TVec2D<T>::operator -= (const TVec2D<T2> &v)
{
	x -= v.x;
	y -= v.y;
}

template <class T>
template <class T2>
inline void TVec2D<T>::operator *= (const T2 s)
{
	x *= s;
	y *= s;
}

template <class T>
template <class T2>
inline void TVec2D<T>::operator *= (const TVec2D<T2> &v)
{
	x *= v.x;
	y *= v.y;
}

template <class T>
template <class T2>
inline void TVec2D<T>::operator /= (const T2 s)
{
	// one division for floating point vectors; integers divide each component
	if constexpr (std::is_floating_point_v<T>)
	{
		using R = decltype(x / s);
		const R invS = R(1) / s;
		x *= invS;
		y *= invS;
	}
	else
	{
		x /= s;
		y /= s;
	}
}

template <class T>
template <class T2>
void TVec2D<T>::operator /= (const TVec2D<T2> &v)
{
	x /= v.x;
	y /= v.y;
}

template <typename T, typename T2>
inline TVec2D<T> operator + (const TVec2D<T> &u, const TVec2D<T2> &v)
{
	return TVec2D<T>(u.x + v.x, u.y + v.y);
}

template <typename T, typename T2>
inline TVec2D<T> operator + (const TVec2D<T> &v, const T2 s)
{
	return TVec2D<T>(v.x + s, v.y + s);
}

template <typename T, typename T2>
inline TVec2D<T> operator + (const T s, const TVec2D<T2> &v)
{
	return TVec2D<T>(v.x + s, v.y + s);
}

template <typename T, typename T2>
inline TVec2D<T> operator - (const TVec2D<T> &u, const TVec2D<T2> &v)
{
	return TVec2D<T>(u.x - v.x, u.y - v.y);
}

template <typename T, typename T2>
inline TVec2D<T> operator - (const TVec2D<T> &v, const T2 s)
{
	return TVec2D<T>(v.x - s, v.y - s);
}

template <typename T, typename T2>
inline TVec2D<T> operator - (const T s, const TVec2D<T> &v)
{
	return TVec2D<T>(v.x - s, v.y - s);
}

template <typename T>
inline TVec2D<T> operator - (const TVec2D<T> &v)
{
	return TVec2D<T>(-v.x, -v.y);
}

template <typename T, typename T2>
inline TVec2D<T> operator * (const TVec2D<T> &u, const TVec2D<T2> &v)
{
	return TVec2D<T>(u.x * v.x, u.y * v.y);
}

template <typename T, typename T2>
inline TVec2D<T> operator * (const T s, const TVec2D<T2> &v)
{
	return TVec2D<T>(v.x * s, v.y * s);
}

template <typename T, typename T2>
inline TVec2D<T> operator * (const TVec2D<T> &v, const T2 s)
{
	return TVec2D<T>(v.x * s, v.y * s);
}

template <typename T, typename T2>
inline TVec2D<T> operator / (const TVec2D<T> &u, const TVec2D<T2> &v)
{
	return TVec2D<T>(u.x / v.x, u.y / v.y);
}

template <typename T, typename T2>
inline TVec2D<T> operator / (const TVec2D<T> &v, const T2 s)
{
	// one division for floating point vectors; integers divide each component
	if constexpr (std::is_floating_point_v<T>)
	{
		using R = decltype(v.x / s);
		const R invS = R(1) / s;
		return TVec2D<T>(v.x * invS, v.y * invS);
	}
	else
	{
		return TVec2D<T>(v.x / s, v.y / s);
	}
}

template <typename T, typename T2>
inline TVec2D<T> operator / (const T s, const TVec2D<T2> &v)
{
	return TVec2D<T>(s / v.x, s / v.y);
}

template <typename T, typename T2>
inline bool operator<=(const TVec2D<T> &u, const TVec2D<T2> &v)
{
	return u.x<=v.x && u.y<=v.y;
}

template <typename T, typename T2>
inline bool operator>=(const TVec2D<T> &u, const TVec2D<T2> &v)
{
	return u.x>=v.x && u.y>=v.y;
}

template <typename T, typename T2>
inline bool operator<(const TVec2D<T> &u, const TVec2D<T2> &v)
{
	return u.x<v.x && u.y<v.y;
}

template <typename T, typename T2>
inline bool operator>(const TVec2D<T> &u, const TVec2D<T2> &v)
{
	return u.x>v.x && u.y>v.y;
}

template <typename T, typename T2>
inline bool operator == (const TVec2D<T> &u, const TVec2D<T2> &v)
{
	return (u.x == v.x && u.y == v.y);
}

template <typename T, typename T2>
inline bool operator != (const TVec2D<T>& u, const TVec2D<T2>& v)
{
	return (u.x != v.x || u.y != v.y);
}

/* --------------------------------------------------------------------------------- */

template <class T>
template <class T2>
inline void TVec3D<T>::operator += (const T2 s)
{
	x += s;
	y += s;
	z += s;
}

template <class T>
template <class T2>
inline void TVec3D<T>::operator += (const TVec3D<T2> &v)
{
	x += v.x;
	y += v.y;
	z += v.z;
}

template <class T>
template <class T2>
inline void TVec3D<T>::operator -= (const T2 s)
{
	x -= s;
	y -= s;
	z -= s;
}

template <class T>
template <class T2>
inline void TVec3D<T>::operator -= (const TVec3D<T2> &v)
{
	x -= v.x;
	y -= v.y;
	z -= v.z;
}

template <class T>
template <class T2>
inline void TVec3D<T>::operator *= (const T2 s)
{
	x *= s;
	y *= s;
	z *= s;
}

template <class T>
template <class T2>
inline void TVec3D<T>::operator *= (const TVec3D<T2> &v)
{
	x *= v.x;
	y *= v.y;
	z *= v.z;
}

template <class T>
template <class T2>
inline void TVec3D<T>::operator /= (const T2 s)
{
	// one division for floating point vectors; integers divide each component
	if constexpr (std::is_floating_point_v<T>)
	{
		using R = decltype(x / s);
		const R invS = R(1) / s;
		x *= invS;
		y *= invS;
		z *= invS;
	}
	else
	{
		x /= s;
		y /= s;
		z /= s;
	}
}

template <class T>
template <class T2>
inline void TVec3D<T>::operator /= (const TVec3D<T2> &v)
{
	x /= v.x;
	y /= v.y;
	z /= v.z;
}

template <typename T, typename T2>
inline TVec3D<T> operator + (const TVec3D<T> &u, const TVec3D<T2> &v)
{
	return TVec3D<T>(u.x + v.x, u.y + v.y, u.z + v.z);
}

template <typename T, typename T2>
inline TVec3D<T> operator + (const TVec3D<T> &v, const T2 s)
{
	return TVec3D<T>(v.x + s, v.y + s, v.z + s);
}

template <typename T, typename T2>
inline TVec3D<T> operator + (const T s, const TVec3D<T2> &v)
{
	return TVec3D<T>(v.x + s, v.y + s, v.z + s);
}

template <typename T, typename T2>
inline TVec3D<T> operator - (const TVec3D<T> &u, const TVec3D<T2> &v)
{
	return TVec3D<T>(u.x - v.x, u.y - v.y, u.z - v.z);
}

template <typename T, typename T2>
inline TVec3D<T> operator - (const TVec3D<T> &v, const T2 s)
{
	return TVec3D<T>(v.x - s, v.y - s, v.z - s);
}

template <typename T, typename T2>
inline TVec3D<T> operator - (const T s, const TVec3D<T2> &v)
{
	return TVec3D<T>(v.x - s, v.y - s, v.z - s);
}

template <typename T>
inline TVec3D<T> operator - (const TVec3D<T> &v)
{
	return TVec3D<T>(-v.x, -v.y, -v.z);
}

template <typename T, typename T2>
inline TVec3D<T> operator * (const TVec3D<T> &u, const TVec3D<T2> &v)
{
	return TVec3D<T>(u.x * v.x, u.y * v.y, u.z * v.z);
}

template <typename T, typename T2>
inline TVec3D<T> operator * (const T s, const TVec3D<T2> &v)
{
	return TVec3D<T>(v.x * s, v.y * s, v.z * s);
}

template <typename T, typename T2>
inline TVec3D<T> operator * (const TVec3D<T> &v, const T2 s)
{
	return TVec3D<T>(v.x * s, v.y * s, v.z * s);
}

template <typename T, typename T2>
inline TVec3D<T> operator / (const TVec3D<T> &u, const TVec3D<T2> &v)
{
	return TVec3D<T>(u.x / v.x, u.y / v.y, u.z / v.z);
}

template <typename T, typename T2>
inline TVec3D<T> operator / (const TVec3D<T> &v, const T2 s)
{
	// one division for floating point vectors; integers divide each component
	if constexpr (std::is_floating_point_v<T>)
	{
		using R = decltype(v.x / s);
		const R invS = R(1) / s;
		return TVec3D<T>(v.x * invS, v.y * invS, v.z * invS);
	}
	else
	{
		return TVec3D<T>(v.x / s, v.y / s, v.z / s);
	}
}

template <typename T, typename T2>
inline TVec3D<T> operator / (const T s, const TVec3D<T2> &v)
{
	return TVec3D<T>(s / v.x, s / v.y, s / v.z);
}

template <typename T, typename T2>
inline TVec3D<T> operator ^ (const TVec3D<T> &u, const TVec3D<T2> &v)
{
	return maCross(u, v);
}

template <typename T, typename T2>
inline bool operator == (const TVec3D<T> &u, const TVec3D<T2> &v)
{
	return (u.x == v.x && u.y == v.y && u.z == v.z);
}

template <typename T, typename T2>
inline bool operator != (const TVec3D<T>& u, const TVec3D<T2>& v)
{
	return (u.x != v.x || u.y != v.y || u.z != v.z);
}

template <typename T, typename T2>
inline T operator & ( const TVec3D<T>& u, const TVec3D<T2>& v )
{
	return u.x*v.x + u.y*v.y + u.z*v.z;
}

template <typename T, typename T2>
inline bool operator <= (const TVec3D<T> &u, const TVec3D<T2> &v)
{
	return u.x<=v.x && u.y<=v.y && u.z<=v.z;
}

template <typename T, typename T2>
inline bool operator >= (const TVec3D<T> &u, const TVec3D<T2> &v)
{
	return u.x>=v.x && u.y>=v.y && u.z>=v.z;
}

template <typename T, typename T2>
inline bool operator < (const TVec3D<T> &u, const TVec3D<T2> &v)
{
	return u.x<v.x && u.y<v.y && u.z<v.z;
}

template <typename T, typename T2>
inline bool operator > (const TVec3D<T> &u, const TVec3D<T2> &v)
{
	return u.x>v.x && u.y>v.y && u.z>v.z;
}

/* --------------------------------------------------------------------------------- */

template <class T>
template <class T2>
inline void TVec4D<T>::operator += (const T2 s)
{
	x += s;
	y += s;
	z += s;
	w += s;
}

template <class T>
template <class T2>
inline void TVec4D<T>::operator += (const TVec4D<T2> &v)
{
	x += v.x;
	y += v.y;
	z += v.z;
	w += v.w;
}

template <class T>
template <class T2>
inline void TVec4D<T>::operator -= (const T2 s)
{
	x -= s;
	y -= s;
	z -= s;
	w -= s;
}

template <class T>
template <class T2>
inline void TVec4D<T>::operator -= (const TVec4D<T2> &v)
{
	x -= v.x;
	y -= v.y;
	z -= v.z;
	w -= v.w;
}

template <class T>
template <class T2>
inline void TVec4D<T>::operator *= (const T2 s)
{
	x *= s;
	y *= s;
	z *= s;
	w *= s;
}

template <class T>
template <class T2>
inline void TVec4D<T>::operator *= (const TVec4D<T2> &v)
{
	x *= v.x;
	y *= v.y;
	z *= v.z;
	w *= v.w;
}

template <class T>
template <class T2>
inline void TVec4D<T>::operator /= (const T2 s)
{
	// one division for floating point vectors; integers divide each component
	if constexpr (std::is_floating_point_v<T>)
	{
		using R = decltype(x / s);
		const R invS = R(1) / s;
		x *= invS;
		y *= invS;
		z *= invS;
		w *= invS;
	}
	else
	{
		x /= s;
		y /= s;
		z /= s;
		w /= s;
	}
}

template <class T>
template <class T2>
inline void TVec4D<T>::operator /= (const TVec4D<T2> &v)
{
	x /= v.x;
	y /= v.y;
	z /= v.z;
	w /= v.w;
}

template <typename T, typename T2>
inline TVec4D<T> operator + (const TVec4D<T> &u, const TVec4D<T2> &v)
{
	return TVec4D<T>(u.x + v.x, u.y + v.y, u.z + v.z, u.w + v.w);
}

template <typename T, typename T2>
inline TVec4D<T> operator + (const TVec4D<T> &v, const T2 s)
{
	return TVec4D<T>(v.x + s, v.y + s, v.z + s, v.w + s);
}

template <typename T, typename T2>
inline TVec4D<T> operator + (const T s, const TVec4D<T2> &v)
{
	return TVec4D<T>(v.x + s, v.y + s, v.z + s, v.w + s);
}

template <typename T, typename T2>
inline TVec4D<T> operator - (const TVec4D<T> &u, const TVec4D<T2> &v)
{
	return TVec4D<T>(u.x - v.x, u.y - v.y, u.z - v.z, u.w - v.w);
}

template <typename T, typename T2>
inline TVec4D<T> operator - (const TVec4D<T> &v, const T2 s)
{
	return TVec4D<T>(v.x - s, v.y - s, v.z - s, v.w - s);
}

template <typename T, typename T2>
inline TVec4D<T> operator - (const T s, const TVec4D<T2> &v)
{
	return TVec4D<T>(v.x - s, v.y - s, v.z - s, v.w - s);
}

template <typename T>
inline TVec4D<T> operator - (const TVec4D<T> &v)
{
	return TVec4D<T>(-v.x, -v.y, -v.z, -v.w);
}

template <typename T, typename T2>
inline TVec4D<T> operator * (const TVec4D<T> &u, const TVec4D<T2> &v)
{
	return TVec4D<T>(u.x * v.x, u.y * v.y, u.z * v.z, u.w * v.w);
}

template <typename T, typename T2>
inline TVec4D<T> operator * (const T s, const TVec4D<T2> &v)
{
	return TVec4D<T>(v.x * s, v.y * s, v.z * s, v.w * s);
}

template <typename T, typename T2>
inline TVec4D<T> operator * (const TVec4D<T> &v, const T2 s)
{
	return TVec4D<T>(v.x * s, v.y * s, v.z * s, v.w * s);
}

template <typename T, typename T2>
inline TVec4D<T> operator / (const TVec4D<T> &u, const TVec4D<T2> &v)
{
	return TVec4D<T>(u.x / v.x, u.y / v.y, u.z / v.z, u.w / v.w);
}

template <typename T, typename T2>
inline TVec4D<T> operator / (const TVec4D<T> &v, const T2 s)
{
	// one division for floating point vectors; integers divide each component
	if constexpr (std::is_floating_point_v<T>)
	{
		using R = decltype(v.x / s);
		const R invS = R(1) / s;
		return TVec4D<T>(v.x * invS, v.y * invS, v.z * invS, v.w * invS);
	}
	else
	{
		return TVec4D<T>(v.x / s, v.y / s, v.z / s, v.w / s);
	}
}

template <typename T, typename T2>
inline TVec4D<T> operator / (const T s, const TVec4D<T2> &v)
{
	return TVec4D<T>(s / v.x, s / v.y, s / v.z, s / v.w);
}

template <typename T, typename T2>
inline bool operator == (const TVec4D<T> &u, const TVec4D<T2> &v)
{
	return (u.x == v.x && u.y == v.y && u.z == v.z && u.w == v.w);
}

template <typename T, typename T2>
inline bool operator != (const TVec4D<T>& u, const TVec4D<T2>& v)
{
	return (u.x != v.x || u.y != v.y || u.z != v.z || u.w != v.w);
}

/* --------------------------------------------------------------------------------- */

// compares vector2 with epsilon
template <typename T>
inline bool maSimilar(const TVec2D<T> &u, const TVec2D<T> &v, const T eps)
{
	return	maSimilar(u.x, v.x, eps) &&
			maSimilar(u.y, v.y, eps);
}

// compares vector3 with epsilon
template <typename T>
inline bool maSimilar(const TVec3D<T> &u, const TVec3D<T> &v, const T eps)
{
	return	maSimilar(u.x, v.x, eps) &&
			maSimilar(u.y, v.y, eps) &&
			maSimilar(u.z, v.z, eps);
}

template <typename T>
inline bool maSimilar(const TVec4D<T> &u, const TVec4D<T> &v, const T eps)
{
	return	maSimilar(u.x, v.x, eps) &&
			maSimilar(u.y, v.y, eps) &&
			maSimilar(u.z, v.z, eps) &&
			maSimilar(u.w, v.w, eps);
}

template <typename T>
inline bool maIsValid(const TVec2D<T>& vec)
{
	return !maIsNan(vec.x) && !maIsNan(vec.y);
}

template <typename T>
inline bool maIsValid(const TVec3D<T>& vec)
{
	return !maIsNan(vec.x) && !maIsNan(vec.y) && !maIsNan(vec.z);
}

template <typename T>
inline bool maIsValid(const TVec4D<T>& vec)
{
	return !maIsNan(vec.x) && !maIsNan(vec.y) && !maIsNan(vec.z) && !maIsNan(vec.w);
}

template <typename T>
inline bool maIsFinite(const TVec2D<T>& vec)
{
	return maIsFinite(vec.x) && maIsFinite(vec.y);
}

template <typename T>
inline bool maIsFinite(const TVec3D<T>& vec)
{
	return maIsFinite(vec.x) && maIsFinite(vec.y) && maIsFinite(vec.z);
}

template <typename T>
inline bool maIsFinite(const TVec4D<T>& vec)
{
	return maIsFinite(vec.x) && maIsFinite(vec.y) && maIsFinite(vec.z) && maIsFinite(vec.w);
}

template <typename T>
inline T maDot(const TVec2D<T> &u, const TVec2D<T> &v)
{
	return u.x * v.x + u.y * v.y;
}

template <typename T>
inline T maDot(const TVec3D<T> &u, const TVec3D<T> &v)
{
	return u.x * v.x + u.y * v.y + u.z * v.z;
}

template <typename T>
inline T maDot(const TVec4D<T> &u, const TVec4D<T> &v)
{
	return u.x * v.x + u.y * v.y + u.z * v.z + u.w * v.w;
}

template <typename T>
inline T maLerp(const T u, const T v, const float x)
{
	return u + x * (v - u);
}

inline float maBezierMix(const float a, const float b, float t) {
	// degree 1
	return a * (1.0f - t) + b * t;
}

inline float maBezierQuadratic(const float p0, const float p1, const float p2, const float t)
{
	// degree 2
	float p01 = maBezierMix(p0, p1, t);
	float p12 = maBezierMix(p1, p2, t);
	return maBezierMix(p01, p12, t);
}

inline float maBezierCubic(const float p0, const float t0, const float t1, const float p1, const float s)
{
	float x, xx, ss, xs3, a;

	x = 1.0f - s;
	xx = x * x;
	ss = s * s;
	xs3 = (s - ss) * 3.0f;
	a = p0 * xx + t0 * xs3;

	return a + s * (t1 * xs3 + p1 * ss - a);
}

inline maVec3 maBezierQuadratic(const maVec3& p1, const maVec3& p2, const maVec3& p3, float t)
{
	const float mu2 = maSqr(t);
	const float mum1 = 1.0f - t;
	const float mum12 = maSqr(mum1);

	maVec3 p;
	p.x = p1.x * mum12 + 2.0f * p2.x * mum1 * t + p3.x * mu2;
	p.y = p1.y * mum12 + 2.0f * p2.y * mum1 * t + p3.y * mu2;
	p.z = p1.z * mum12 + 2.0f * p2.z * mum1 * t + p3.z * mu2;

	return p;
}

template <typename T>
inline TVec2D<T> maLerp(const TVec2D<T> &u, const TVec2D<T> &v, const float x)
{
	return u + x * (v - u);
}

template <typename T>
inline TVec3D<T> maLerp(const TVec3D<T> &u, const TVec3D<T> &v, const float x)
{
	return u + x * (v - u);
}

template <typename T>
inline TVec4D<T> maLerp(const TVec4D<T> &u, const TVec4D<T> &v, const float x)
{
	return u + x * (v - u);
}

template <typename T>
inline TVec2D<T> maLerp(const TVec2D<T> &u, const TVec2D<T> &v, const TVec2D<T> &x)
{
	return u + x * (v - u);
}

template <typename T>
inline TVec3D<T> maLerp(const TVec3D<T> &u, const TVec3D<T> &v, const TVec3D<T> &x)
{
	return u + x * (v - u);
}

template <typename T>
inline TVec4D<T> maLerp(const TVec4D<T> &u, const TVec4D<T> &v, const TVec4D<T> &x)
{
	return u + x * (v - u);
}

template <typename T>
inline T maCerp(const T u0, const T u1, const T u2, const T u3, float x)
{
	T u01 = (u0 - u1);

	T p = (u3 - u2) - u01;
	T q = u01 - p;
	T r = u2 - u0;
	return x * (x * (x * p + q) + r) + u1;
}

template <typename T>
inline TVec2D<T> maCerp(const TVec2D<T> &u0, const TVec2D<T> &u1, const TVec2D<T> &u2, const TVec2D<T> &u3, float x)
{
	TVec2D<T> u01 = (u0 - u1);

	TVec2D<T> p = (u3 - u2) - u01;
	TVec2D<T> q = u01 - p;
	TVec2D<T> r = u2 - u0;
	return x * (x * (x * p + q) + r) + u1;
}

template <typename T>
inline TVec3D<T> maCerp(const TVec3D<T> &u0, const TVec3D<T> &u1, const TVec3D<T> &u2, const TVec3D<T> &u3, float x)
{
	TVec3D<T> u01 = (u0 - u1);

	TVec3D<T> p = (u3 - u2) - u01;
	TVec3D<T> q = u01 - p;
	TVec3D<T> r = u2 - u0;
	return x * (x * (x * p + q) + r) + u1;
}

template <typename T>
inline TVec4D<T> maCerp(const TVec4D<T> &u0, const TVec4D<T> &u1, const TVec4D<T> &u2, const TVec4D<T> &u3, float x)
{
	TVec4D<T> u01 = (u0 - u1);

	TVec4D<T> p = (u3 - u2) - u01;
	TVec4D<T> q = u01 - p;
	TVec4D<T> r = u2 - u0;
	return x * (x * (x * p + q) + r) + u1;
}

template <typename T>
inline T maSameSign(T a, T b)
{
	return a * b >= 0;
}

template <typename T>
inline T maSign(const T v)
{
	return (T)(v > 0) - (v < 0);
}

template <typename T>
inline TVec2D<T> maSign(const TVec2D<T> &v)
{
	return TVec2D<T>(maSign(v.x), maSign(v.y));
}

template <typename T>
inline TVec3D<T> maSign(const TVec3D<T> &v)
{
	return TVec3D<T>(maSign(v.x), maSign(v.y), maSign(v.z));
}

template <typename T>
inline TVec4D<T> maSign(const TVec4D<T> &v)
{
	return TVec4D<T>(maSign(v.x), maSign(v.y), maSign(v.z), maSign(v.w));
}

template <typename T>
T maApproachValue(T v, T t, T s)
{
	const T newValue = v + s;

	const T diffBefore = v - t;
	const T diffAfter = newValue - t;

	return (diffBefore * diffAfter < 0.0f || maAbs(diffAfter) > maAbs(diffBefore)) ? t : newValue;
}

template <typename T, typename T2>
inline TVec2D<T> maClamp(const TVec2D<T> &v, const T2 c0, const T2 c1)
{
	return TVec2D<T>(maMin(maMax(v.x, c0), c1), maMin(maMax(v.y, c0), c1));
}

template <typename T>
inline TVec2D<T> maClamp(const TVec2D<T> &v, const TVec2D<T> &c0, const TVec2D<T> &c1)
{
	return TVec2D<T>(maMin(maMax(v.x, c0.x), c1.x), maMin(maMax(v.y, c0.y), c1.y));
}

template <typename T, typename T2>
inline TVec3D<T> maClamp(const TVec3D<T> &v, const T2 c0, const T2 c1)
{
	return TVec3D<T>(maMin(maMax(v.x, c0), c1), maMin(maMax(v.y, c0), c1), maMin(maMax(v.z, c0), c1));
}

template <typename T>
inline TVec3D<T> maClamp(const TVec3D<T> &v, const TVec3D<T> &c0, const TVec3D<T> &c1)
{
	return TVec3D<T>(maMin(maMax(v.x, c0.x), c1.x), maMin(maMax(v.y, c0.y), c1.y), maMin(maMax(v.z, c0.z), c1.z));
}

template <typename T, typename T2>
inline TVec4D<T> maClamp(const TVec4D<T> &v, const T2 c0, const T2 c1)
{
	return TVec4D<T>(maMin(maMax(v.x, c0), c1), maMin(maMax(v.y, c0), c1), maMin(maMax(v.z, c0), c1), maMin(maMax(v.z, c0), c1));
}

template <typename T>
inline TVec4D<T> maClamp(const TVec4D<T> &v, const TVec4D<T> &c0, const TVec4D<T> &c1)
{
	return TVec4D<T>(maMin(maMax(v.x, c0.x), c1.x), maMin(maMax(v.y, c0.y), c1.y), maMin(maMax(v.z, c0.z), c1.z), maMin(maMax(v.w, c0.w), c1.w));
}

template <typename T>
inline TVec2D<T> maNormalize(const TVec2D<T> &v)
{
	T invLen = T(1.0) / maSqrt(maDot(v, v));
	return v * invLen;
}

template <typename T>
inline T maNormalizeSelf(TVec2D<T> &v)
{
	T len = maSqrt(maDot(v, v));
	v *= T(1.0) / len;
	return len;
}

template <typename T>
inline TVec3D<T> maNormalize(const TVec3D<T> &v)
{
	T invLen = T(1.0) / maSqrt(maDot(v, v));
	return v * invLen;
}

template <typename T>
inline T maNormalizeSelf(TVec3D<T> &v)
{
	T len = maSqrt(maDot(v, v));
	v *= T(1.0) / len;
	return len;
}

template <typename T>
inline TVec4D<T> maNormalize(const TVec4D<T> &v)
{
	T invLen = T(1.0) / maSqrt(maDot(v, v));
	return v * invLen;
}

template <typename T>
inline T maNormalizeSelf(TVec4D<T> &v)
{
	T len = maSqrt(maDot(v, v));
	v *= T(1.0) / len;
	return len;
}

template <typename T>
inline TVec2D<T> maFastNormalize(const TVec2D<T> &v)
{
	T invLen = maRsqrt(maDot(v, v));
	return v * invLen;
}

template <typename T>
inline TVec3D<T> maFastNormalize(const TVec3D<T> &v)
{
	T invLen = maRsqrt(maDot(v, v));
	return v * invLen;
}

template <typename T>
inline TVec4D<T> maFastNormalize(const TVec4D<T> &v)
{
	T invLen = maRsqrt(maDot(v, v));
	return v * invLen;
}

//-----------------------

template <typename T>
inline T maLength(const TVec2D<T> &v)
{
	return maSqrt(maDot(v, v));
}

template <typename T>
inline T maLength(const TVec3D<T> &v)
{
	return maSqrt(maDot(v, v));
}

template <typename T>
inline T maLength(const TVec4D<T> &v)
{
	return maSqrt(maDot(v, v));
}

// computes squared length of vector2
template <typename T>
inline T maLengthSqr(const TVec2D<T> &v)
{
	return maDot(v,v);
}

// computes squared length of vector3
template <typename T>
inline T maLengthSqr(const TVec3D<T> &v)
{
	return maDot(v,v);
}

// computes squared length of vector4
template <typename T>
inline T maLengthSqr(const TVec4D<T> &v)
{
	return maDot(v,v);
}

//-----------------------

template <typename T>
inline TVec2D<T> maReflect(const TVec2D<T>& v, const TVec2D<T>& normal)
{
	T n = maDot(v, normal);
	return v - 2 * n * normal;
}

template <typename T>
inline TVec3D<T> maReflect(const TVec3D<T> &v, const TVec3D<T> &normal)
{
	T n = maDot(v, normal);
	return v - 2 * n * normal;
}

template <typename T>
inline T maDistance(const TVec2D<T> &u, const TVec2D<T> &v)
{
    TVec2D<T> d = u - v;
	return maSqrt(maDot(d, d));
}

template <typename T>
inline T maDistance(const TVec3D<T> &u, const TVec3D<T> &v)
{
    TVec3D<T> d = u - v;
	return maSqrt(maDot(d, d));
}

template <typename T>
inline T maDistance(const TVec4D<T> &u, const TVec4D<T> &v)
{
    TVec4D<T> d = u - v;
	return maSqrt(maDot(d, d));
}

template <typename T>
inline T maDistanceSqr(const TVec2D<T>& u, const TVec2D<T>& v)
{
	TVec2D<T> d = u - v;
	return maDot(d, d);
}

template <typename T>
inline T maDistanceSqr(const TVec3D<T>& u, const TVec3D<T>& v)
{
	TVec3D<T> d = u - v;
	return maDot(d, d);
}

template <typename T>
inline T maDistanceSqr(const TVec4D<T>& u, const TVec4D<T>& v)
{
	TVec4D<T> d = u - v;
	return maDot(d, d);
}

// performs normalized balance vector2
template <typename T>
inline TVec2D<T> maBalance(const TVec2D<T> &v)
{
	TVec2D<T> tmp(v);

	T invLen = 1.0f / maSqrt(maDot(v, v));

	tmp *= invLen;

	return TVec2D<T>(maAbs(v.x)*tmp.x,
					maAbs(v.y)*tmp.y);
}

// performs normalized balance vector3
template <typename T>
inline TVec3D<T> maBalance(const TVec3D<T> &v)
{
	TVec3D<T> tmp(v);

	T invLen = 1.0f / maSqrt(maDot(v, v));

	tmp *= invLen;

	return TVec3D<T>(maAbs(v.x)*tmp.x,
					maAbs(v.y)*tmp.y,
					maAbs(v.z)*tmp.z);
}

// performs normalized balance vector4
template <typename T>
inline TVec4D<T> maBalance(const TVec4D<T> &v)
{
	TVec4D<T> tmp(v);

	T invLen = 1.0f / maSqrt(maDot(v, v));

	tmp *= invLen;

	return TVec4D<T>(maAbs(v.x)*tmp.x,
					maAbs(v.y)*tmp.y,
					maAbs(v.z)*tmp.z,
					maAbs(v.w)*tmp.w);
}

template <typename T>
TVec3D<T> maRotateVectorAroundAxis(const TVec3D<T>& v, float theta, const TVec3D<T>& axis)
{
	T cs,sn;
	maSinCos(theta, &sn, &cs);
    
    const TVec3D<T> t0 = v * cs;
    const TVec3D<T> t1 = maCross(axis, v) * sn;
    const TVec3D<T> t2 = axis * maDot(axis, v) * (1.0 - cs);
    
    return t0 + t1 + t2;
}

template <typename T>
TVec3D<T> maRotateVectorXZ(const TVec3D<T>& vector, float theta)
{
	T cs,sn;
	maSinCos(theta, &sn, &cs);

	TVec3D<T> out = vector;
	out.x = vector.x * cs - vector.z * sn;
	out.z = vector.x * sn + vector.z * cs;
	return out;
}

template <typename T>
TVec3D<T> maRotateVectorXY(const TVec3D<T>& vector, float theta)
{
	T cs,sn;
	maSinCos(theta, &sn, &cs);

	TVec3D<T> out = vector;
	out.x = vector.x * cs - vector.y * sn;
	out.y = vector.x * sn + vector.y * cs;
	return out;
}

template <typename T>
TVec3D<T> maRotateVectorYZ(const TVec3D<T>& vector,float theta)
{
	T cs,sn;
	maSinCos(theta, &sn, &cs);

	TVec3D<T> out = vector;
	out.y = vector.y * cs - vector.z * sn;
	out.z = vector.y * sn + vector.z * cs;
	return out;
}

template <typename T>
inline T maPlaneDistance(const TVec3D<T> &normal, const T offset, const TVec3D<T> &point)
{
    return point.x * normal.x + point.y * normal.y + point.z * normal.z + offset;
}

template <typename T>
inline T maPlaneDistance(const TVec4D<T> &plane, const TVec3D<T> &point)
{
    return point.x * plane.x + point.y * plane.y + point.z * plane.z + plane.w;
}

template <typename T>
inline T maSCurve(const T t)
{
	return t * t * (3 - 2 * t);
}

template <typename T>
inline TVec3D<T> maCross(const TVec3D<T> &u, const TVec3D<T> &v)
{
	return TVec3D<T>(u.y * v.z - v.y * u.z, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x);
}

template <typename T>
inline T maCross(const TVec2D<T> &u, const TVec2D<T> &v)
{
	return u.x * v.y - u.y * v.x;
}

template <typename T>
inline T maLineProjection(const TVec2D<T> &start, const TVec2D<T> &end, const TVec2D<T> &point)
{
	TVec2D<T> v = end - start;
	const T d = maDot(v, v);

	if (d < F_EPS) return (T)0;

	return maDot(v, point - start) / d;
}

template <typename T>
inline T maLineProjection(const TVec3D<T> &start, const TVec3D<T> &end, const TVec3D<T> &point)
{
	TVec3D<T> v = end - start;
	const T d = maDot(v, v);

	if (d < F_EPS) return (T)0;

	return maDot(v, point - start) / d;
}

template <typename T>
inline T maLineSegProjection(const TVec2D<T> &start, const TVec2D<T> &end, const TVec2D<T> &point)
{
	return maClamp(maLineProjection(start, end, point), (T)0, (T)1);
}

template <typename T>
inline T maLineSegProjection(const TVec3D<T> &start, const TVec3D<T> &end, const TVec3D<T> &point)
{
	return maClamp(maLineProjection(start, end, point), (T)0, (T)1);
}

const float _oneBy255 = 1.0f / 255.0f;

template <typename CHAR_T>
inline maColor maHexToColor3(CHAR_T* rgb)
{
	// parse color string
	char hexcolor[6];

	for (int i = 0; i < 6 && *rgb; i++)
		hexcolor[i] = *rgb++;

	// This looks weird
	char* pend;

	char r[3] = { hexcolor[0], hexcolor[1], 0 };
	char g[3] = { hexcolor[2], hexcolor[3], 0 };
	char b[3] = { hexcolor[4], hexcolor[5], 0 };

	return ColorRGB(
		strtol(r, &pend, 16) * _oneBy255,
		strtol(g, &pend, 16) * _oneBy255,
		strtol(b, &pend, 16) * _oneBy255);
}

template <typename CHAR_T>
inline maColor maHexToColor4(CHAR_T* rgba)
{
	// parse color string
	char hexcolor[8];

	for (int i = 0; i < 8 && *rgba; i++)
		hexcolor[i] = *rgba++;

	// This looks weird
	char* pend;

	char r[3] = { hexcolor[0], hexcolor[1], 0 };
	char g[3] = { hexcolor[2], hexcolor[3], 0 };
	char b[3] = { hexcolor[4], hexcolor[5], 0 };
	char a[3] = { hexcolor[6], hexcolor[7], 0 };

	return ColorRGBA(
		strtol(r, &pend, 16) * _oneBy255,
		strtol(g, &pend, 16) * _oneBy255,
		strtol(b, &pend, 16) * _oneBy255,
		strtol(a, &pend, 16) * _oneBy255);
}

//-------------------------------------------------------------------------------------------------
// SSE2 versions of the float Vector4D operations, the same operation on each component

#ifdef MATH_SIMD_SSE2

inline TVec4D<float> operator + (const TVec4D<float>& u, const TVec4D<float>& v)
{
	TVec4D<float> out;
	_mm_storeu_ps(&out.x, _mm_add_ps(_mm_loadu_ps(&u.x), _mm_loadu_ps(&v.x)));
	return out;
}

inline TVec4D<float> operator - (const TVec4D<float>& u, const TVec4D<float>& v)
{
	TVec4D<float> out;
	_mm_storeu_ps(&out.x, _mm_sub_ps(_mm_loadu_ps(&u.x), _mm_loadu_ps(&v.x)));
	return out;
}

inline TVec4D<float> operator * (const TVec4D<float>& u, const TVec4D<float>& v)
{
	TVec4D<float> out;
	_mm_storeu_ps(&out.x, _mm_mul_ps(_mm_loadu_ps(&u.x), _mm_loadu_ps(&v.x)));
	return out;
}

inline TVec4D<float> operator * (const TVec4D<float>& v, const float s)
{
	TVec4D<float> out;
	_mm_storeu_ps(&out.x, _mm_mul_ps(_mm_loadu_ps(&v.x), _mm_set1_ps(s)));
	return out;
}

inline TVec4D<float> operator * (const float s, const TVec4D<float>& v)
{
	return v * s;
}

#endif // MATH_SIMD_SSE2

//-------------------------------------------------------------------------------------------------
// Fixed point vectors: 32768 is the largest 16.16 number, the squares overflow from about 181,
// so the products and lengths are computed in float

#ifndef FLOAT_AS_FREAL

inline float maDot(const maFixVec3& u, const maFixVec3& v)
{
	return maDot(maVec3(u), maVec3(v));
}

inline float maLengthSqr(const maFixVec3& v)
{
	return maLengthSqr(maVec3(v));
}

inline float maLength(const maFixVec3& v)
{
	return maLength(maVec3(v));
}

// the difference is exact in fixed point
inline float maDistanceSqr(const maFixVec3& u, const maFixVec3& v)
{
	return maLengthSqr(maVec3(u - v));
}

inline float maDistance(const maFixVec3& u, const maFixVec3& v)
{
	return maLength(maVec3(u - v));
}

inline maVec3 maNormalize(const maFixVec3& v)
{
	return maNormalize(maVec3(v));
}

#endif // FLOAT_AS_FREAL

#endif // VECTOR_INLINE_H
