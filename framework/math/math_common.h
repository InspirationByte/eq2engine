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

#define RAD2DEG( x )			( (x) * M_RAD2DEG )
#define DEG2RAD( x )			( (x) * M_DEG2RAD )
#define M_SQR( x )				sqr(x)

// Math routines done in optimized assembly math package routines
inline void SinCos( float radians, float *sine, float *cosine )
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
inline void SinCos( double radians, double *sine, double *cosine )
{
	// GCC handles better...
	*sine = sin(radians);
	*cosine = cos(radians);
}

// It computes a fast 1 / sqrtf(v) approximation
inline float rsqrtf( float v )
{
	// TODO: __mm_rsqrt_ss as it's faster on new machines
	float v_half = v * 0.5f;
    int i = *(int *) &v;
    i = 0x5f3759df - (i >> 1);
    v = *(float *) &i;
    return v * (1.5f - v_half * v * v);
}

// square root of float and double, the same bits as sqrtf and sqrt;
// without their errno check of negative values, and float stays float
inline float fsqrt(const float x)
{
#ifdef MATH_SIMD_SSE2
	return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x)));
#else
	return sqrtf(x);
#endif
}

inline double fsqrt(const double x)
{
	return sqrt(x);
}

// other types (integer and fixed point vectors): the float square root, as sqrtf took them
template<typename T>
inline float fsqrt(const T x)
{
	return fsqrt(static_cast<float>(x));
}

inline float sincf( const float x )
{
	return (x == 0.0f) ? 1.0f : sinf(x) / x;
}

inline float intAdjustf(const float x, const float diff = 0.01f)
{
	float f = roundf(x);

	return (fabsf(f - x) < diff)? f : x;
}

inline unsigned int getClosestPowerOfTwo(const unsigned int x)
{
	unsigned int i = 1;
	while (i < x) i += i;

	if (4 * x < 3 * i) i >>= 1;
	return i;
}

inline unsigned int getUpperPowerOfTwo(const unsigned int x)
{
	unsigned int i = 1;
	while (i < x) i += i;

	return i;
}

inline unsigned int getLowerPowerOfTwo(const unsigned int x)
{
	unsigned int i = 1;
	while (i <= x) i += i;

	return i >> 1;
}

inline bool fsimilar( float a, float b, float cmp = F_EPS )
{
	return fabs(a-b) < cmp;
}

inline bool fsimilar( double a, double b, double cmp = F_EPS )
{
	return fabs(a-b) < cmp;
}

constexpr bool isPowerOf2(int v)
{
    return v && ((v & (v - 1)) == 0);
}

inline uint nextPowerOf2(uint v)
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
inline T clamp(const T v, const T2 c0, const T2 c1)
{
	return min((T)max((T)v, (T)c0), (T)c1);
}

// Remap a value in the range [A,B] to [C,D].
inline float RemapVal(float val, float A, float B, float C, float D)
{
	return C + (D - C) * (val - A) / (B - A);
}

// Remap a value in the range [A,B] to [C,D] and clamp result to [C,D]
// Either range may be descending (B < A or D < C). An empty range A == B gives C below A, D otherwise.
inline float RemapValClamp(float val, float A, float B, float C, float D)
{
	if (A == B)
		return val < A ? C : D;

	const float t = min(max((val - A) / (B - A), 0.0f), 1.0f);
	return C + (D - C) * t;
}

template<typename T>
inline constexpr T sqr(const T x)
{
	return x * x;
}

template<typename T>
inline bool fisNan(const T x)
{
	static_assert(std::is_same_v<float, T> || std::is_same_v<double, T>, "fIsNaN accepts only float and double types");
	return x != x;
}

template<typename T>
inline bool fisFinite(const T x)
{
	static_assert(std::is_same_v<float, T> || std::is_same_v<double, T>, "fisFinite accepts only float and double types");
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