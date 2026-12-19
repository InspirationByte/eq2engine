//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium fixed point math
//////////////////////////////////////////////////////////////////////////////////

#include "math_common.h"
#include "FixedMath.h"

#ifndef FLOAT_AS_FREAL

FReal FPmath::abs(const FReal& f)
{
	return (f.raw < 0) ? -f : f;
}

FReal FPmath::sign(const FReal& f)
{
	return ((f.raw > 0) ? 1 : (f.raw < 0) ? -1 : 0);
}

FReal FPmath::floor(const FReal& f)
{
	return f & ~(FPMATH_ONE - 1);
}

FReal FPmath::ceil(const FReal& f)
{
	return (f.raw & (FPMATH_ONE - 1)) ? FPmath::floor(f) + 1 : f;
}

FReal FPmath::sqrt(const FReal& f)
{
	if (f.raw <= 0)
		return FReal(0, 0);

	// the 16.16 square root is the integer square root of raw << 16, found bit by bit
	uint64 num = uint64(f.raw) << FPMATH_DECIMAL_BITS;
	uint64 res = 0;
	uint64 bit = uint64(1) << 46; // the largest power of four below 2^47
	while (bit > num)
		bit >>= 2;

	while (bit != 0)
	{
		if (num >= res + bit)
		{
			num -= res + bit;
			res = (res >> 1) + bit;
		}
		else
		{
			res >>= 1;
		}
		bit >>= 2;
	}

	// the remainder is above the root when the exact root is closer to the next number
	if (num > res)
		++res;

	return FReal(static_cast<int>(res), 0);
}

// sin(pi / 2 * x) for x in [-1, 1] as 2.30 numbers; the polynomial of Hastings,
// Approximations For Digital Computers, has the max error of 5.3e-9
static int fixedSinQuarter(const int64 x)
{
	constexpr int64 C1 = 1686629704;	// 1.57079631847
	constexpr int64 C3 = 693598253;		// 0.64596371106
	constexpr int64 C5 = 85566142;		// 0.07968967928
	constexpr int64 C7 = 5018418;		// 0.00467376557
	constexpr int64 C9 = 162655;		// 0.00015148419

	const int64 x2 = (x * x) >> 30;
	int64 r = C7 - ((x2 * C9) >> 30);
	r = C5 - ((x2 * r) >> 30);
	r = C3 - ((x2 * r) >> 30);
	r = C1 - ((x2 * r) >> 30);
	r = (x * r) >> 30;

	// rounded to 16.16
	return static_cast<int>((r + (1 << 13)) >> 14);
}

// the angle plus the quarter turns, in quarter turns, as the 2.30 argument of fixedSinQuarter
static int64 fixedSinArgument(const FReal& rad, const int quarterTurns)
{
	// 2 / pi with 32 fraction bits: the product is in quarter turns with 48 fraction bits
	constexpr int64 TWO_BY_PI = 2734261102;

	// 30 fraction bits; a full turn is 4 quarter turns, the mask takes the angle in [0, 4)
	int64 x = ((int64(rad.raw) * TWO_BY_PI) >> 18) + (int64(quarterTurns) << 30);
	x &= (int64(1) << 32) - 1;

	// sin(pi / 2 * x) is the same for x in (1, 3] mirrored around 2 and for x in (3, 4) less 4
	if (x > (int64(3) << 30))
		x -= int64(1) << 32;
	else if (x > (int64(1) << 30))
		x = (int64(1) << 31) - x;

	return x;
}

FReal FPmath::sin(const FReal& rad)
{
	return FReal(fixedSinQuarter(fixedSinArgument(rad, 0)), 0);
}

FReal FPmath::cos(const FReal& rad)
{
	// cos(a) = sin(a + pi / 2)
	return FReal(fixedSinQuarter(fixedSinArgument(rad, 1)), 0);
}

FReal FPmath::tan(const FReal& rad)
{
	const FReal c = FPmath::cos(rad);
	if (c.raw == 0)
		return c; // TODO: the infinity has no 16.16 number

	return FPmath::sin(rad) / c;
}

#endif // FLOAT_AS_FREAL
