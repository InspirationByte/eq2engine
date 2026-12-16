//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Common math and logics
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "ds/common_types.h"
#include <math.h>
#include <float.h>
#include <type_traits>

// SSE2 paths of the hot operations; they give the same bits as the scalar code:
// the same operations in the same order for each component, and SSE2 has no FMA
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#define MATH_SIMD_SSE2
#endif

enum ECubeSide : int
{
	POSITIVE_X = 0,
	NEGATIVE_X,
	POSITIVE_Y,
	NEGATIVE_Y,
	POSITIVE_Z,
	NEGATIVE_Z,

	CUBESIDE_FIRST = 0,
	CUBESIDE_LAST = 5,
	CUBESIDE_COUNT,
};

constexpr const float F_EPS			= 0.00001f;
constexpr const float F_INFINITY	= 1900000.0f;
constexpr const float F_UNDEF		= 888.888f;

constexpr const double M_PI_D		= 3.14159265358979323846264338327950288;
constexpr const float M_PI_F		= float(M_PI_D);
constexpr const float M_PI_HALF_F	= M_PI_F * 0.5f;
constexpr const float M_PI_2_F		= M_PI_F * 2.0f;

constexpr const float M_RAD2DEG		= (180.f / M_PI_F);
constexpr const float M_DEG2RAD		= (M_PI_F / 180.f);

// x * M_RAD2DEG / x * M_DEG2RAD: the result has the type of the product, as with the old macros
template<typename T>
constexpr auto maRad2Deg(const T x)
{
	return x * M_RAD2DEG;
}

template<typename T>
constexpr auto maDeg2Rad(const T x)
{
	return x * M_DEG2RAD;
}

// Math routines done in optimized assembly math package routines
inline void maSinCos( float radians, float *sine, float *cosine )
{
#if defined(_WIN32) && !defined(_WIN64)
	_asm
	{
		fld		DWORD PTR [radians]
		fsincos

		mov edx, DWORD PTR [cosine]
		mov eax, DWORD PTR [sine]

		fstp DWORD PTR [edx]
		fstp DWORD PTR [eax]
	}
#else
	*sine = sin(radians);
	*cosine = cos(radians);
#endif
}

// Math routines done in optimized assembly math package routines
inline void maSinCos( double radians, double *sine, double *cosine )
{
	// GCC handles better...
	*sine = sin(radians);
	*cosine = cos(radians);
}

// It computes a fast 1 / sqrtf(v) approximation
inline float maRsqrt( float v )
{
	// TODO: __mm_rsqrt_ss as it's faster on new machines
	float v_half = v * 0.5f;
    int i = *(int *) &v;
    i = 0x5f3759df - (i >> 1);
    v = *(float *) &i;
    return v * (1.5f - v_half * v * v);
}

// square root of float and double, the same bits as sqrtf and sqrt;
// without their errno check of negative values, and float stays float.
// Not fsqrt: glibc declares float fsqrt(double), a narrowing function of TS 18661-1
inline float maSqrt(const float x)
{
#ifdef MATH_SIMD_SSE2
	return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x)));
#else
	return sqrtf(x);
#endif
}

inline double maSqrt(const double x)
{
	return sqrt(x);
}

// other types (integer and fixed point vectors): the float square root, as sqrtf took them
template<typename T>
inline float maSqrt(const T x)
{
	return maSqrt(static_cast<float>(x));
}

// C library math functions with the ma prefix: the float overloads call the f suffixed functions,
// the double ones the plain functions, so the results keep their bits
inline float maSin(const float x)
{
	return sinf(x);
}

inline double maSin(const double x)
{
	return sin(x);
}

inline float maCos(const float x)
{
	return cosf(x);
}

inline double maCos(const double x)
{
	return cos(x);
}

inline float maTan(const float x)
{
	return tanf(x);
}

inline double maTan(const double x)
{
	return tan(x);
}

inline float maAsin(const float x)
{
	return asinf(x);
}

inline double maAsin(const double x)
{
	return asin(x);
}

inline float maAcos(const float x)
{
	return acosf(x);
}

inline double maAcos(const double x)
{
	return acos(x);
}

inline float maAtan(const float x)
{
	return atanf(x);
}

inline double maAtan(const double x)
{
	return atan(x);
}

inline float maFloor(const float x)
{
	return floorf(x);
}

inline double maFloor(const double x)
{
	return floor(x);
}

inline float maCeil(const float x)
{
	return ceilf(x);
}

inline double maCeil(const double x)
{
	return ceil(x);
}

inline float maRound(const float x)
{
	return roundf(x);
}

inline double maRound(const double x)
{
	return round(x);
}

inline float maAbs(const float x)
{
	return fabsf(x);
}

inline double maAbs(const double x)
{
	return fabs(x);
}

inline int maAbs(const int x)
{
	return abs(x);
}

inline float maExp(const float x)
{
	return expf(x);
}

inline double maExp(const double x)
{
	return exp(x);
}

inline float maLog(const float x)
{
	return logf(x);
}

inline double maLog(const double x)
{
	return log(x);
}

inline float maAtan2(const float y, const float x)
{
	return atan2f(y, x);
}

inline double maAtan2(const double y, const double x)
{
	return atan2(y, x);
}

inline float maMod(const float x, const float y)
{
	return fmodf(x, y);
}

inline double maMod(const double x, const double y)
{
	return fmod(x, y);
}

inline float maPow(const float x, const float y)
{
	return powf(x, y);
}

inline double maPow(const double x, const double y)
{
	return pow(x, y);
}

inline float maSinc( const float x )
{
	return (x == 0.0f) ? 1.0f : maSin(x) / x;
}

inline float maIntAdjust(const float x, const float diff = 0.01f)
{
	float f = maRound(x);

	return (maAbs(f - x) < diff)? f : x;
}

inline unsigned int maClosestPowerOfTwo(const unsigned int x)
{
	unsigned int i = 1;
	while (i < x) i += i;

	if (4 * x < 3 * i) i >>= 1;
	return i;
}

inline unsigned int maUpperPowerOfTwo(const unsigned int x)
{
	unsigned int i = 1;
	while (i < x) i += i;

	return i;
}

inline unsigned int maLowerPowerOfTwo(const unsigned int x)
{
	unsigned int i = 1;
	while (i <= x) i += i;

	return i >> 1;
}

inline bool maSimilar( float a, float b, float cmp = F_EPS )
{
	return maAbs(a-b) < cmp;
}

inline bool maSimilar( double a, double b, double cmp = F_EPS )
{
	return maAbs(a-b) < cmp;
}

constexpr bool maIsPowerOf2(int v)
{
    return v && ((v & (v - 1)) == 0);
}

inline uint maNextPowerOf2(uint v)
{
	v--;
	v |= v >> 1;
	v |= v >> 2;
	v |= v >> 4;
	v |= v >> 8;
	v |= v >> 16;
	v++;
	return v;
}

template <typename T, typename T2>
inline T maClamp(const T v, const T2 c0, const T2 c1)
{
	return maMin((T)maMax((T)v, (T)c0), (T)c1);
}

// Remap a value in the range [A,B] to [C,D].
inline float maRemapVal(float val, float A, float B, float C, float D)
{
	return C + (D - C) * (val - A) / (B - A);
}

// Remap a value in the range [A,B] to [C,D] and clamp result to [C,D]
// Either range may be descending (B < A or D < C). An empty range A == B gives C below A, D otherwise.
inline float maRemapValClamp(float val, float A, float B, float C, float D)
{
	if (A == B)
		return val < A ? C : D;

	const float t = maMin(maMax((val - A) / (B - A), 0.0f), 1.0f);
	return C + (D - C) * t;
}

template<typename T>
inline constexpr T maSqr(const T x)
{
	return x * x;
}

template<typename T>
inline bool maIsNan(const T x)
{
	static_assert(std::is_same_v<float, T> || std::is_same_v<double, T>, "maIsNan accepts only float and double types");
	return x != x;
}

template<typename T>
inline bool maIsFinite(const T x)
{
	static_assert(std::is_same_v<float, T> || std::is_same_v<double, T>, "maIsFinite accepts only float and double types");
	// false for infinity and NaN
	return isfinite(x);
}

#include "Vector.h"
#include "FVector.h"
#include "Matrix.h"
#include "BoundingBox.h"
#include "Quaternion.h"
#include "Transform.h"
#include "Plane.h"
#include "Volume.h"
#include "Rectangle.h"

#include "Vector.inl"
#include "Matrix.inl"
#include "Quaternion.inl"
