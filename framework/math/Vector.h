//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Vector math base (2D,3D,4D)
//////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef __is_identifier // Compatibility with non-clang compilers.
#if !__is_identifier(_Float16)
typedef _Float16 half;
#define FLOAT16_BUILTIN
#endif
#endif

#ifndef FLOAT16_BUILTIN
struct half
{
	unsigned short sh;

	half() {};
    half(const float x);
	operator float () const;
};
#endif // !FLOAT16_BUILTIN

// Vector 2D
template <class T>
struct TVec2D
{
	T x, y;

	TVec2D<T>() {}

	template <class T2>
	TVec2D(const TVec2D<T2>& other) 
		: x((T)other.x), y((T)other.y) {}

	constexpr TVec2D<T>(const T ixy)
		: x(ixy), y(ixy)
	{}

	constexpr TVec2D<T>(const T ix, const T iy)
		: x(ix), y(iy)
	{}

	operator T* () const { return (T*)&x; }
	explicit operator const T* () const { return (T*)&x; }

	template <class T2>
	void operator += (const T2 s);

	template <class T2>
	void operator += (const TVec2D<T2> &v);

	template <class T2>
	void operator -= (const T2 s);

	template <class T2>
	void operator -= (const TVec2D<T2> &v);

	template <class T2>
	void operator *= (const T2 s);

	template <class T2>
	void operator *= (const TVec2D<T2> &v);

	template <class T2>
	void operator /= (const T2 s);

	template <class T2>
	void operator /= (const TVec2D<T2> &v);
};

template <typename T, typename T2>
TVec2D<T> operator + (const TVec2D<T> &u, const TVec2D<T2> &v);

template <typename T, typename T2>
TVec2D<T> operator + (const TVec2D<T> &v, const T2 s);

template <typename T, typename T2>
TVec2D<T> operator + (const T s, const TVec2D<T2> &v);

template <typename T, typename T2>
TVec2D<T> operator - (const TVec2D<T> &u, const TVec2D<T2> &v);

template <typename T, typename T2>
TVec2D<T> operator - (const TVec2D<T> &v, const T2 s);

template <typename T, typename T2>
TVec2D<T> operator - (const T s, const TVec2D<T2> &v);

template <typename T>
TVec2D<T> operator - (const TVec2D<T> &v);

template <typename T, typename T2>
TVec2D<T> operator * (const TVec2D<T> &u, const TVec2D<T2> &v);

template <typename T, typename T2>
TVec2D<T> operator * (const T s, const TVec2D<T2> &v);

template <typename T, typename T2>
TVec2D<T> operator * (const TVec2D<T> &v, const T2 s);

template <typename T, typename T2>
TVec2D<T> operator / (const TVec2D<T> &u, const TVec2D<T2> &v);

template <typename T, typename T2>
TVec2D<T> operator / (const TVec2D<T> &v, const T2 s);

template <typename T, typename T2>
TVec2D<T> operator / (const T s, const TVec2D<T2> &v);

template <typename T, typename T2>
bool operator <= (const TVec2D<T> &u, const TVec2D<T2> &v);

template <typename T, typename T2>
bool operator >= (const TVec2D<T> &u, const TVec2D<T2> &v);

template <typename T, typename T2>
bool operator < (const TVec2D<T> &u, const TVec2D<T2> &v);

template <typename T, typename T2>
bool operator > (const TVec2D<T> &u, const TVec2D<T2> &v);

template <typename T, typename T2>
bool operator == (const TVec2D<T> &u, const TVec2D<T2> &v);

template <typename T, typename T2>
bool operator != (const TVec2D<T>& u, const TVec2D<T2>& v);

/* --------------------------------------------------------------------------------- */

template <class T>
struct TVec3D
{
	T x, y, z;

	TVec3D<T>() {}

	template <class T2>
	TVec3D(const TVec3D<T2>& other) 
		: x((T)other.x), y((T)other.y), z((T)other.z)
	{}

	constexpr TVec3D<T>(const T ixyz)
		: x(ixyz), y(ixyz), z(ixyz)
	{}

	constexpr TVec3D<T>(const T ix, const T iy, const T iz)
		: x(ix), y(iy), z(iz)
	{}

	TVec3D<T>(const TVec2D<T>& iv, const T iz)
		: x(iv.x), y(iv.y), z(iz)
	{}

	TVec3D<T>(const T ix, const TVec2D<T>& iv)
		: x(ix), y(iv.x), z(iv.y)
	{}

	operator T* () const { return (T*)&x; }
	explicit operator const T* () const { return (T*)&x; }

	const TVec2D<T>& xy() const { return *(TVec2D<T>*)&x; }
	const TVec2D<T>& yz() const { return *(TVec2D<T>*)&y; }
	TVec2D<T> xz() const { return TVec2D<T>(x, z); }

	template <class T2>
	void operator += (const T2 s);

	template <class T2>
	void operator += (const TVec3D<T2> &v);

	template <class T2>
	void operator -= (const T2 s);

	template <class T2>
	void operator -= (const TVec3D<T2> &v);

	template <class T2>
	void operator *= (const T2 s);

	template <class T2>
	void operator *= (const TVec3D<T2> &v);

	template <class T2>
	void operator /= (const T2 s);

	template <class T2>
	void operator /= (const TVec3D<T2> &v);
};

template <typename T, typename T2>
TVec3D<T> operator + (const TVec3D<T> &u, const TVec3D<T2> &v);

template <typename T, typename T2>
TVec3D<T> operator + (const TVec3D<T> &v, const T2 s);

template <typename T, typename T2>
TVec3D<T> operator + (const T s, const TVec3D<T2> &v);

template <typename T, typename T2>
TVec3D<T> operator - (const TVec3D<T> &u, const TVec3D<T2> &v);

template <typename T, typename T2>
TVec3D<T> operator - (const TVec3D<T> &v, const T2 s);

template <typename T, typename T2>
TVec3D<T> operator - (const T s, const TVec3D<T2> &v);

template <typename T>
TVec3D<T> operator - (const TVec3D<T> &v);

template <typename T, typename T2>
TVec3D<T> operator * (const TVec3D<T> &u, const TVec3D<T2> &v);

template <typename T, typename T2>
TVec3D<T> operator * (const T s, const TVec3D<T2> &v);

template <typename T, typename T2>
TVec3D<T> operator * (const TVec3D<T> &v, const T2 s);

template <typename T, typename T2>
TVec3D<T> operator / (const TVec3D<T> &u, const TVec3D<T2> &v);

template <typename T, typename T2>
TVec3D<T> operator / (const TVec3D<T> &v, const T2 s);

template <typename T, typename T2>
TVec3D<T> operator / (const T s, const TVec3D<T2> &v);

template <typename T, typename T2>
TVec3D<T> operator ^ (const TVec3D<T> &u, const TVec3D<T2> &v);

template <typename T, typename T2>
T operator & ( const TVec3D<T>& u, const TVec3D<T2>& v );

template <typename T, typename T2>
bool operator == (const TVec3D<T> &u, const TVec3D<T2> &v);

template <typename T, typename T2>
bool operator != (const TVec3D<T>& u, const TVec3D<T2>& v);

template <typename T, typename T2>
bool operator <= (const TVec3D<T> &u, const TVec3D<T2> &v);

template <typename T, typename T2>
bool operator >= (const TVec3D<T> &u, const TVec3D<T2> &v);

template <typename T, typename T2>
bool operator < (const TVec3D<T> &u, const TVec3D<T2> &v);

template <typename T, typename T2>
bool operator > (const TVec3D<T> &u, const TVec3D<T2> &v);


/* --------------------------------------------------------------------------------- */

template <class T>
struct TVec4D
{
	T x, y, z, w;

	TVec4D<T>() {}

	template <class T2>
	TVec4D(const TVec4D<T2>& other) 
		: x((T)other.x), y((T)other.y), z((T)other.z), w((T)other.w) 
	{}

	constexpr TVec4D<T>(const T ixyzw)
		: x(ixyzw), y(ixyzw), z(ixyzw), w(ixyzw)
	{}

	constexpr TVec4D<T>(const T ix, const T iy, const T iz, const T iw)
		: x(ix), y(iy), z(iz), w(iw)
	{}

	TVec4D<T>(const TVec2D<T>& iv, const T iz, const T iw)
		: x(iv.x), y(iv.y), z(iz), w(iw)
	{}

	TVec4D<T>(const T ix, const TVec2D<T>& iv, const T iw)
		: x(ix), y(iv.x), z(iv.y), w(iw)
	{}

	TVec4D<T>(const T ix, const T iy, const TVec2D<T>& iv)
		: x(ix), y(iy), z(iv.x), w(iv.y)
	{}

	TVec4D<T>(const TVec2D<T>& iv0, const TVec2D<T>& iv1)
		: x(iv0.x), y(iv0.y), z(iv1.x), w(iv1.y)
	{}

	TVec4D<T>(const TVec3D<T>& iv, const T iw)
		: x(iv.x), y(iv.y), z(iv.z), w(iw)
	{}

	TVec4D<T>(const T ix, const TVec3D<T>& iv)
		: x(ix), y(iv.x), z(iv.y), w(iv.z)
	{}

	operator T* () const { return (T*)&x; }
	explicit operator const T* () const { return (T*)&x; }

	TVec3D<T>& xyz() { return *(TVec3D<T>*)&x; }
	TVec3D<T>& yzw() { return *(TVec3D<T>*)&y; }

	const TVec3D<T>& xyz() const { return *(TVec3D<T>*)&x; }
	const TVec3D<T>& yzw() const { return *(TVec3D<T>*)&y; }

	const TVec2D<T>& xy() const { return *(TVec2D<T>*)&x; }
	const TVec2D<T>& yz() const { return *(TVec2D<T>*)&y; }
	const TVec2D<T>& zw() const { return *(TVec2D<T>*)&z; }

	TVec2D<T> xz() const { return TVec2D<T>(x, z); }
	TVec2D<T> xw() const { return TVec2D<T>(x, w); }
	TVec2D<T> yw() const { return TVec2D<T>(y, w); }

	template <class T2>
	void operator += (const T2 s);

	template <class T2>
	void operator += (const TVec4D<T2> &v);

	template <class T2>
	void operator -= (const T2 s);

	template <class T2>
	void operator -= (const TVec4D<T2> &v);

	template <class T2>
	void operator *= (const T2 s);

	template <class T2>
	void operator *= (const TVec4D<T2> &v);

	template <class T2>
	void operator /= (const T2 s);

	template <class T2>
	void operator /= (const TVec4D<T2> &v);
};

template <typename T, typename T2>
TVec4D<T> operator + (const TVec4D<T> &u, const TVec4D<T2> &v);

template <typename T, typename T2>
TVec4D<T> operator + (const TVec4D<T> &v, const T2 s);

template <typename T, typename T2>
TVec4D<T> operator + (const T s, const TVec4D<T2> &v);

template <typename T, typename T2>
TVec4D<T> operator - (const TVec4D<T> &u, const TVec4D<T2> &v);

template <typename T, typename T2>
TVec4D<T> operator - (const TVec4D<T> &v, const T2 s);

template <typename T, typename T2>
TVec4D<T> operator - (const T s, const TVec4D<T2> &v);

template <typename T>
TVec4D<T> operator - (const TVec4D<T> &v);

template <typename T, typename T2>
TVec4D<T> operator * (const TVec4D<T> &u, const TVec4D<T2> &v);

template <typename T, typename T2>
TVec4D<T> operator * (const T s, const TVec4D<T2> &v);

template <typename T, typename T2>
TVec4D<T> operator * (const TVec4D<T> &v, const T2 s);

template <typename T, typename T2>
TVec4D<T> operator / (const TVec4D<T> &u, const TVec4D<T2> &v);

template <typename T, typename T2>
TVec4D<T> operator / (const TVec4D<T> &v, const T2 s);

template <typename T, typename T2>
TVec4D<T> operator / (const T s, const TVec4D<T2> &v);

template <typename T, typename T2>
bool operator == (const TVec4D<T> &u, const TVec4D<T2> &v);

template <typename T, typename T2>
bool operator != (const TVec4D<T>& u, const TVec4D<T2>& v);

// define common vector types
using maVec2  = TVec2D<float>;
using maVec3  = TVec3D<float>;
using maVec4  = TVec4D<float>;
using maIntVec2 = TVec2D<int>;
using maIntVec3 = TVec3D<int>;
using maIntVec4 = TVec4D<int>;

/* --------------------------------------------------------------------------------- */

// compares vector2 with epsilon
template <typename T>
bool		maSimilar(const TVec2D<T> &u, const TVec2D<T> &v, const T eps);

// compares vector3 with epsilon
template <typename T>
bool		maSimilar(const TVec3D<T> &u, const TVec3D<T> &v, const T eps);

// compares vector4 with epsilon
template <typename T>
bool		maSimilar(const TVec4D<T> &u, const TVec4D<T> &v, const T eps);

template <typename T>
bool		maIsValid(const TVec2D<T>& vec);

template <typename T>
bool		maIsValid(const TVec3D<T>& vec);

template <typename T>
bool		maIsValid(const TVec4D<T>& vec);

template <typename T>
bool		maIsFinite(const TVec2D<T>& vec);

template <typename T>
bool		maIsFinite(const TVec3D<T>& vec);

template <typename T>
bool		maIsFinite(const TVec4D<T>& vec);

// vector2 dot product
template <typename T>
T			maDot(const TVec2D<T> &u, const TVec2D<T> &v);

// vector3 dot product
template <typename T>
T			maDot(const TVec3D<T> &u, const TVec3D<T> &v);

// vector4 dot product
template <typename T>
T			maDot(const TVec4D<T> &u, const TVec4D<T> &v);

// linear interpolation by single value
template <typename T>
T			maLerp(const T u, const T v, const float x);

// quadratic bezier interpolation
float		maBezierQuadratic(const float p0, const float p1, const float p2, const float t);

// quadratic bezier interpolation
maVec3	maBezierQuadratic(const maVec3& p1, const maVec3& p2, const maVec3& p3, float t);

// cubic bezier interpolation
float		maBezierCubic(const float p0, const float t0, const float t1, const float p1, const float s);

// vector2 linear interpolation by single value
template <typename T>
TVec2D<T>	maLerp(const TVec2D<T> &u, const TVec2D<T> &v, const float x);

// vector3 linear interpolation by single value
template <typename T>
TVec3D<T>	maLerp(const TVec3D<T> &u, const TVec3D<T> &v, const float x);

// vector4 linear interpolation by single value
template <typename T>
TVec4D<T>	maLerp(const TVec4D<T> &u, const TVec4D<T> &v, const float x);

// vector2 linear interpolation by vector value
template <typename T>
TVec2D<T>	maLerp(const TVec2D<T> &u, const TVec2D<T> &v, const TVec2D<T> &x);

// vector3 linear interpolation by vector value
template <typename T>
TVec3D<T>	maLerp(const TVec3D<T> &u, const TVec3D<T> &v, const TVec3D<T> &x);

// vector4 linear interpolation by vector value
template <typename T>
TVec4D<T>	maLerp(const TVec4D<T> &u, const TVec4D<T> &v, const TVec4D<T> &x);

// cubic interpolation
template <typename T>
T			maCerp(const T u0, const T u1, const T u2, const T u3, float x);

// vector2 cubic interpolation
template <typename T>
TVec2D<T>	maCerp(const TVec2D<T> &u0, const TVec2D<T> &u1, const TVec2D<T> &u2, const TVec2D<T> &u3, float x);

// vector3 cubic interpolation
template <typename T>
TVec3D<T>	maCerp(const TVec3D<T> &u0, const TVec3D<T> &u1, const TVec3D<T> &u2, const TVec3D<T> &u3, float x);

// vector4 cubic interpolation
template <typename T>
TVec4D<T>	maCerp(const TVec4D<T> &u0, const TVec4D<T> &u1, const TVec4D<T> &u2, const TVec4D<T> &u3, float x);

// sign comparison
template <typename T>
T			maSameSign(T a, T b);

// returns sign of value (-1 or 1)
template <typename T>
T			maSign(const T v);

// returns vector2 sign of value (-1 or 1)
template <typename T>
TVec2D<T>	maSign(const TVec2D<T> &v);

// returns vector3 sign of value (-1 or 1)
template <typename T>
TVec3D<T>	maSign(const TVec3D<T> &v);

// returns vector4 sign of value (-1 or 1)
template <typename T>
TVec4D<T>	maSign(const TVec4D<T> &v);

// returns value + step with error correction of difference overflowing a target value
template <typename T>
T			maApproachValue(T v, T t, T s);

// clamps value (v) to min (c0) and max (c1)
template <typename T, typename T2>
T			maClamp(const T v, const T2 c0, const T2 c1);

// clamps vector2 value (v) to min (c0) and max (c1)
template <typename T, typename T2>
TVec2D<T>	maClamp(const TVec2D<T> &v, const T2 c0, const T2 c1);

// clamps vector2 value (v) to min vector2 (c0) and max vector2 (c1)
template <typename T>
TVec2D<T>	maClamp(const TVec2D<T> &v, const TVec2D<T> &c0, const TVec2D<T> &c1);

// clamps vector3 value (v) to min (c0) and max (c1)
template <typename T, typename T2>
TVec3D<T>	maClamp(const TVec3D<T> &v, const T2 c0, const T2 c1);

// clamps vector3 value (v) to min vector3 (c0) and max vector3 (c1)
template <typename T>
TVec3D<T>	maClamp(const TVec3D<T> &v, const TVec3D<T> &c0, const TVec3D<T> &c1);

// clamps vector2 value (v) to min (c0) and max (c1)
template <typename T, typename T2>
TVec4D<T>	maClamp(const TVec4D<T> &v, const T2 c0, const T2 c1);

// clamps vector4 value (v) to min vector4 (c0) and max vector4 (c1)
template <typename T>
TVec4D<T>	maClamp(const TVec4D<T> &v, const TVec4D<T> &c0, const TVec4D<T> &c1);

// OpenGL-like function, returns vec copy
#define		maSaturate(x) maClamp(x, 0.0f, 1.0f)

// normalizes vector2, returns copy
template <typename T>
TVec2D<T>	maNormalize(const TVec2D<T> &v);

// normalizes vector2, returning length
template <typename T>
T			maNormalizeSelf(TVec2D<T> &v);

// normalizes vector3, returns vec copy
template <typename T>
TVec3D<T>	maNormalize(const TVec3D<T> &v);

// normalizes vector3, returning length
template <typename T>
T			maNormalizeSelf(TVec3D<T> &v);

// normalizes vector4, returns vec copy
template <typename T>
TVec4D<T>	maNormalize(const TVec4D<T> &v);

// normalizes vector4, returning length
template <typename T>
T			maNormalizeSelf(TVec4D<T> &v);

// normalizes vector2, returns vec copy (fast)
template <typename T>
TVec2D<T>	maFastNormalize(const TVec2D<T> &v);

// normalizes vector3, returns vec copy (fast)
template <typename T>
TVec3D<T>	maFastNormalize(const TVec3D<T> &v);

// normalizes vector4, returns vec copy (fast)
template <typename T>
TVec4D<T>	maFastNormalize(const TVec4D<T> &v);

// computes length of vector2
template <typename T>
T			maLength(const TVec2D<T> &v);

// computes length of vector3
template <typename T>
T			maLength(const TVec3D<T> &v);

// computes length of vector4
template <typename T>
T			maLength(const TVec4D<T> &v);

// computes squared length of vector2
template <typename T>
T			maLengthSqr(const TVec2D<T> &v);

// computes squared length of vector3
template <typename T>
T			maLengthSqr(const TVec3D<T> &v);

// computes squared length of vector4
template <typename T>
T			maLengthSqr(const TVec4D<T> &v);

// reflects vector3 point by normal
template <typename T>
TVec3D<T>	maReflect(const TVec3D<T> &v, const TVec3D<T> &normal);

// computes distance from u to v vector2
template <typename T>
T			maDistance(const TVec2D<T> &u, const TVec2D<T> &v);

// computes distance from u to v vector3
template <typename T>
T			maDistance(const TVec3D<T> &u, const TVec3D<T> &v);

// computes distance from u to v vector4
template <typename T>
T			maDistance(const TVec4D<T> &u, const TVec4D<T> &v);

// computes squared distance from u to v vector2
template <typename T>
T			maDistanceSqr(const TVec2D<T>& u, const TVec2D<T>& v);

// computes squared distance from u to v vector3
template <typename T>
T			maDistanceSqr(const TVec3D<T>& u, const TVec3D<T>& v);

// computes squared distance from u to v vector4
template <typename T>
T			maDistanceSqr(const TVec4D<T>& u, const TVec4D<T>& v);

// performs normalized balance vector2
template <typename T>
TVec2D<T>	maBalance(const TVec2D<T> &v);

// performs normalized balance vector3
template <typename T>
TVec3D<T>	maBalance(const TVec3D<T> &v);

// performs normalized balance vector4
template <typename T>
TVec4D<T>	maBalance(const TVec4D<T> &v);

// rotates vector around specified axis
template <typename T>
TVec3D<T> 	maRotateVectorAroundAxis(const TVec3D<T>& v, float theta, const TVec3D<T>& axis);

// rotates vector around y axis
template <typename T>
TVec3D<T>	maRotateVectorXZ(const TVec3D<T>& v, float theta);

// rotates vector around z axis
template <typename T>
TVec3D<T>	maRotateVectorXY(const TVec3D<T>& v, float theta);

// rotates vector around x axis
template <typename T>
TVec3D<T>	maRotateVectorYZ(const TVec3D<T>& v, float theta);

// computes direction vectors from angles (degrees)
void		maAngleVectors(const maVec3& angles, maVec3& forward);
void		maAngleVectors(const maVec3& angles, maVec3& forward, maVec3& right);
void		maAngleVectors(const maVec3& angles, maVec3& forward, maVec3& right, maVec3& up);

// computes ZXY angles in degrees from given direction vector
maVec3	maVectorAngles(const maVec3& forward);

// computes other direction vectors from one
void		maVectorVectors( const maVec3& forward, maVec3& right, maVec3& up );

// computes distance to plane
template <typename T>
T			maPlaneDistance(const TVec3D<T> &normal, const T offset, const TVec3D<T> &point);

// computes distance to plane (TVec4D<T> threats as plane equation)
template <typename T>
T			maPlaneDistance(const TVec4D<T> &plane, const TVec3D<T> &point);

// computes S-Curve
template <typename T>
T			maSCurve(const T t);

// computes fractional of value
float		maFract(float value);

// crossproduct of two vectors
template <typename T>
TVec3D<T>	maCross(const TVec3D<T> &u, const TVec3D<T> &v);

// z of the crossproduct of two 2D vectors (u.x * v.y - u.y * v.x): positive when v turns
// counter-clockwise from u with X to the right and Y up
template <typename T>
T			maCross(const TVec2D<T> &u, const TVec2D<T> &v);

// returns interpolation offset (a.k.a backwards lerp)
template <typename T>
T			maLineProjection(const TVec2D<T> &start, const TVec2D<T> &end, const TVec2D<T> &point);

// returns interpolation offset (a.k.a backwards lerp)
template <typename T>
T			maLineProjection(const TVec3D<T> &start, const TVec3D<T> &end, const TVec3D<T> &point);

// interpolation offset of the segment point nearest to the point, in [0, 1]; 0 for a segment without length
template <typename T>
T			maLineSegProjection(const TVec2D<T> &start, const TVec2D<T> &end, const TVec2D<T> &point);

template <typename T>
T			maLineSegProjection(const TVec3D<T> &start, const TVec3D<T> &end, const TVec3D<T> &point);

static const TVec2D<float> vec2_zero = TVec2D<float>(0.0f);
static const TVec3D<float> vec3_zero = TVec3D<float>(0.0f);
static const TVec4D<float> vec4_zero = TVec4D<float>(0.0f);

static const TVec2D<float> vec2_unit = TVec2D<float>(1.0f);
static const TVec3D<float> vec3_unit = TVec3D<float>(1.0f);
static const TVec4D<float> vec4_unit = TVec4D<float>(1.0f);

static const TVec3D<float> vec3_undef = TVec3D<float>(F_UNDEF);
static const TVec4D<float> vec4_undef = TVec4D<float>(F_UNDEF);
static const TVec3D<float> vec3_infinity = TVec3D<float>(F_INFINITY);
static const TVec4D<float> vec4_infinity = TVec4D<float>(F_INFINITY);

static const TVec3D<float> vec3_right = TVec3D<float>(1.0f, 0.0f, 0.0f);
static const TVec3D<float> vec3_up = TVec3D<float>(0.0f, 1.0f, 0.0f);
static const TVec3D<float> vec3_forward = TVec3D<float>(0.0f, 0.0f, 1.0f);

static const TVec3D<float> vec3_xz = TVec3D<float>(1.0f, 0.0f, 1.0f);
static const TVec3D<float> vec3_xy = TVec3D<float>(1.0f, 1.0f, 0.0f);
static const TVec3D<float> vec3_yz = TVec3D<float>(0.0f, 1.0f, 1.0f);

//-------------------------------------------------------------------

// FIXME: remove color vectors?
using ColorRGB = TVec3D<float>;
using ColorRGBA = TVec4D<float>;

struct maColor
{
	union {
		TVec4D<float> v;
		struct {
			float r, g, b, a;
		};
	};

	maColor() {}

	maColor(uint u)
		: r(float(u & 255) / 255.0f), g(float((u >> 8) & 255) / 255.0f), b(float((u >> 16) & 255) / 255.0f), a(float((u >> 24) & 255) / 255.0f) {}

	maColor(uint u, bool _ARGB)
		: b(float(u & 255) / 255.0f), g(float((u >> 8) & 255) / 255.0f), r(float((u >> 16) & 255) / 255.0f), a(float((u >> 24) & 255) / 255.0f) {}

	maColor(float r, float g, float b)
		: r(r), g(g), b(b), a(1.0f) {}

	maColor(float r, float g, float b, float a)
		: r(r), g(g), b(b), a(a) {}

	maColor(int r, int g, int b)
		: r(float(r & 255) / 255.0f), g(float(g & 255) / 255.0f), b(float(b & 255) / 255.0f) {}

	maColor(int r, int g, int b, int a)
		: r(float(r & 255) / 255.0f), g(float(g & 255) / 255.0f), b(float(b & 255) / 255.0f), a(float(a & 255) / 255.0f) {}

	maColor(const maVec3& rgb)
		: r(rgb.x), g(rgb.y), b(rgb.z), a(1.0f) {}

	maColor(const maVec3& rgb, float a)
		: r(rgb.x), g(rgb.y), b(rgb.z), a(a) {}

	maColor(const maVec4& rgba)
		: v(rgba) {}

	maColor& operator=(uint u)
	{
		r = float(u & 255) / 255.0f;
		g = float(u >> 8 & 255) / 255.0f;
		b = float(u >> 16 & 255) / 255.0f;
		a = float(u >> 24 & 255) / 255.0f;
		return *this;
	}

	maColor& operator=(const maVec4& rgba)
	{ 
		v = rgba;
		return *this;
	}

	ColorRGB& rgb()						{ return *(maVec3*)&r; }
	const ColorRGB& rgb() const			{ return *(maVec3*)&r; }

	ColorRGBA& rgba()					{ return v; }
	const ColorRGBA& rgba() const		{ return v; }

	operator const ColorRGB&() const { return *(maVec3*)&r; }
	operator const ColorRGBA&() const { return v; }

	inline uint pack() const 
	{
		const uint cr = r * 255.0f;
		const uint cg = g * 255.0f;
		const uint cb = b * 255.0f;
		const uint ca = a * 255.0f;
		return cr | (cg << 8) | (cb << 16) | (ca << 24);
	}

	// Convert rgb to hsv ([0-1],[0-1],[0-1]), from Foley & van Dam p592
	// Optimized http://lolengine.net/blog/2013/01/13/fast-rgb-to-hsv
	inline maVec3 toHSV() const
	{
		maVec3 vec = rgb();
		float K = 0.0f;
		if (vec.y < vec.z)
		{
			QuickSwap(vec.y, vec.z);
			K = -1.0f;
		}
		if (vec.x < vec.y)
		{
			QuickSwap(vec.x, vec.y);
			K = -2.0f / 6.0f - K;
		}

		const float chroma = vec.x - maMin(vec.y, vec.z);

		maVec3 hsv;
		hsv.x = maAbs(K + (vec.y - vec.z) / (6.0f * chroma + 1e-20f));
		hsv.y = chroma / (vec.x + 1e-20f);
		hsv.z = vec.x;
		return hsv;
	}

	inline void setHSV(const maVec3& hsv)
	{
		setHSV(hsv.x, hsv.y, hsv.z);
	}

	// Convert hsv floats ([0-1],[0-1],[0-1]) to rgb, from Foley & van Dam p593
	// also http://en.wikipedia.org/wiki/HSL_and_HSV
	inline void setHSV(float h, float s, float v)
	{
		if (s == 0.0f)
		{
			// gray
			r = g = b = v;
			return;
		}

		h = maMod(h, 1.0f) / (60.0f / 360.0f);
		const int   i = (int)h;
		const float f = h - (float)i;
		const float p = v * (1.0f - s);
		const float q = v * (1.0f - s * f);
		const float t = v * (1.0f - s * (1.0f - f));

		switch (i)
		{
			case 0: r = v; g = t; b = p; break;
			case 1: r = q; g = v; b = p; break;
			case 2: r = p; g = v; b = t; break;
			case 3: r = p; g = q; b = v; break;
			case 4: r = t; g = p; b = v; break;
			case 5: 
			default: r = v; g = p; b = q; break;
		}
	}
};

// converts Ting-point colors to single UINT color (as in D3D)
uint		maToRGBA(const maColor& u);

// converts Ting-point colors to single UINT color (as in D3D)
uint		maToBGRA(const maColor& u);

template <typename CHAR_T>
maColor		maHexToColor3(CHAR_T* rgb);

template <typename CHAR_T>
maColor		maHexToColor4(CHAR_T* rgba);

maColor		maRgbeToRGB(unsigned char* rgbe);
uint		maRgbToRGBE8(const maColor& rgb);
uint		maRgbToRGB9E5(const maColor& rgb);

uint 		maLerpRGBAPacked(uint a, uint b, float v);

// pre-defined colors
static const maColor color_black		= maColor(0xFF000000, true);
static const maColor color_white		= maColor(0xFFFFFFFF, true);
static const maColor color_red		= maColor(0xFFFF0000, true);
static const maColor color_orange	= maColor(0xFFFFA500, true);
static const maColor color_yellow	= maColor(0xFFFFFF00, true);
static const maColor color_magenta	= maColor(0xFFFF00FF, true);
static const maColor color_purple	= maColor(0xFFFA00FA, true);
static const maColor color_blue		= maColor(0xFF0000FF, true);
static const maColor color_green		= maColor(0xFF00F900, true);
static const maColor color_cyan		= maColor(0xFF00FFFF, true);
static const maColor color_brown		= maColor(0xFFA52A2A, true);
static const maColor color_gray		= maColor(0xFF808080, true);
