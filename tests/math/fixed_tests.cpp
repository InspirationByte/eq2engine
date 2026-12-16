//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: FixedMath tests: FReal is 16.16 fixed point, physics keeps the
//				positions in FVector3D
//////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#include "core/core_common.h"
#include "math_test_utils.h"

#ifndef FLOAT_AS_FREAL

static constexpr int FIXED_SAMPLES = 512;

static FVector3D fixedTestPos(MathTestInputs& in, float range)
{
	const Vector3D v = in.Vec3(range);
	return FVector3D(v);
}

TEST(MATH_FIXED_TESTS, Conversions)
{
	EXPECT_EQ(FReal(1).raw, FPMATH_ONE);
	EXPECT_EQ(FReal(1.5f).raw, FPMATH_ONE + FPMATH_HALF);
	EXPECT_EQ(FReal(-1.5f).raw, -(FPMATH_ONE + FPMATH_HALF));

	// float to fixed point truncates towards zero
	EXPECT_EQ(FReal(1.0f / 65536.0f * 1.5f).raw, 1);
	EXPECT_EQ(FReal(-1.0f / 65536.0f * 1.5f).raw, -1);

	// every 16.16 number below 256 is exact in float
	EXPECT_EQ(float(FReal(12345, 0)), 12345.0f / 65536.0f);
	EXPECT_EQ(float(FReal(-255 * FPMATH_ONE - 1, 0)), -255.0f - 1.0f / 65536.0f);

	const FVector3D fv(Vector3D(100.25f, -3.5f, 2000.0f));
	EXPECT_EQ(fv.x.raw, int(100.25 * 65536));
	EXPECT_EQ(Vector3D(fv), Vector3D(100.25f, -3.5f, 2000.0f));
}

TEST(MATH_FIXED_TESTS, ArithmeticReference)
{
	MathTestInputs in(301);
	for (int i = 0; i < FIXED_SAMPLES; ++i)
	{
		const FReal a = in.Float(-150.0f, 150.0f);
		const FReal b = in.Float(-150.0f, 150.0f);
		const FReal c = in.Float(0.5f, 100.0f);

		EXPECT_EQ((a + b).raw, a.raw + b.raw);
		EXPECT_EQ((a - b).raw, a.raw - b.raw);
		EXPECT_EQ((a * b).raw, int((int64(a.raw) * int64(b.raw)) >> 16));
		EXPECT_EQ((a / c).raw, int((int64(a.raw) << 16) / int64(c.raw)));
		EXPECT_EQ(a < b, a.raw < b.raw);
	}
}

// the squares of 16.16 numbers overflow from about 181: lengths and distances must not
TEST(MATH_FIXED_TESTS, LengthsDoNotOverflow)
{
	const FVector3D origin(0);
	const FVector3D far(Vector3D(300.0f, 0.0f, 400.0f));

	EXPECT_EQ(float(maDistance(origin, far)), 500.0f);
	EXPECT_EQ(float(maDistance(far, origin)), 500.0f);
	EXPECT_EQ(float(maLength(FVector3D(Vector3D(-3000.0f, 0.0f, 0.0f)))), 3000.0f);
	EXPECT_EQ(float(maLengthSqr(far)), 250000.0f);
	EXPECT_EQ(float(maDistanceSqr(origin, far)), 250000.0f);
	EXPECT_EQ(float(maDot(far, FVector3D(Vector3D(2.0f, 0.0f, 0.0f)))), 600.0f);

	const Vector3D dir = Vector3D(maNormalize(far));
	EXPECT_NEAR(dir.x, 0.6f, 1e-6f);
	EXPECT_NEAR(dir.z, 0.8f, 1e-6f);

	MathTestInputs in(302);
	for (int i = 0; i < FIXED_SAMPLES; ++i)
	{
		const FVector3D a = fixedTestPos(in, 8000.0f);
		const FVector3D b = fixedTestPos(in, 8000.0f);
		const float ref = maLength(Vector3D(a) - Vector3D(b));
		EXPECT_NEAR(float(maDistance(a, b)), ref, ref * 1e-6f + 1e-3f);
	}
}

static constexpr float FIXED_ULP = 1.0f / 65536.0f;

static double fixedToDouble(const FReal x)
{
	return double(x.raw) / 65536.0;
}

// the containers and the network copy the positions as memory
static_assert(std::is_trivially_copyable_v<FReal>);
static_assert(std::is_trivially_copyable_v<FVector3D>);

TEST(MATH_FIXED_TESTS, Operators)
{
	const FReal a(3.5f);
	const FReal b(-1.25f);
	EXPECT_EQ((a ^ b).raw, a.raw ^ b.raw);
	EXPECT_TRUE(bool(!FReal(0)));
	EXPECT_FALSE(bool(!a));

	EXPECT_EQ(FPmath::abs(b).raw, -b.raw);
	EXPECT_EQ(FPmath::sign(b).raw, -FPMATH_ONE);
	EXPECT_EQ(FPmath::sign(FReal(0)).raw, 0);
	EXPECT_EQ(FPmath::floor(FReal(-1.5f)).raw, -2 * FPMATH_ONE);
	EXPECT_EQ(FPmath::floor(FReal(2.75f)).raw, 2 * FPMATH_ONE);
	EXPECT_EQ(FPmath::ceil(FReal(-1.5f)).raw, -FPMATH_ONE);
	EXPECT_EQ(FPmath::ceil(FReal(2.25f)).raw, 3 * FPMATH_ONE);
	EXPECT_EQ(FPmath::ceil(FReal(2)).raw, 2 * FPMATH_ONE);
}

TEST(MATH_FIXED_TESTS, Sqrt)
{
	EXPECT_EQ(FPmath::sqrt(FReal(0)).raw, 0);
	EXPECT_EQ(FPmath::sqrt(FReal(-4)).raw, 0);
	EXPECT_EQ(FPmath::sqrt(FReal(4)).raw, 2 * FPMATH_ONE);
	EXPECT_EQ(FPmath::sqrt(FReal(0.25f)).raw, FPMATH_HALF);
	EXPECT_EQ(FPmath::sqrt(FReal(10000)).raw, 100 * FPMATH_ONE);

	// rounded to the nearest: (2r - 1)^2 <= 4n <= (2r + 1)^2, n = raw << 16
	auto checkRaw = [](int raw) {
		const int64 r = FPmath::sqrt(FReal(raw, 0)).raw;
		const int64 n4 = (int64(raw) << 16) * 4;
		EXPECT_LE((2 * r - 1) * (2 * r - 1), n4) << raw;
		EXPECT_GE((2 * r + 1) * (2 * r + 1), n4) << raw;
	};
	checkRaw(1);
	checkRaw(3);
	checkRaw(FPMATH_ONE - 1);
	checkRaw(0x7FFFFFFF);

	MathTestInputs in(304);
	for (int i = 0; i < FIXED_SAMPLES; ++i)
	{
		checkRaw(FReal(in.Float(0.0f, 2.0f)).raw + 1);
		checkRaw(FReal(in.Float(0.0f, 32000.0f)).raw + 1);
	}
}

TEST(MATH_FIXED_TESTS, SinCos)
{
	EXPECT_EQ(FPmath::sin(FReal(0)).raw, 0);
	EXPECT_EQ(FPmath::cos(FReal(0)).raw, FPMATH_ONE);

	// every quadrant has its sign
	EXPECT_GT(FPmath::sin(FReal(2.0f)).raw, 0);
	EXPECT_LT(FPmath::sin(FReal(4.0f)).raw, 0);
	EXPECT_LT(FPmath::sin(FReal(-2.0f)).raw, 0);
	EXPECT_LT(FPmath::cos(FReal(2.0f)).raw, 0);
	EXPECT_GT(FPmath::cos(FReal(5.0f)).raw, 0);

	// within one step of the 16.16 numbers, also for the large angles
	MathTestInputs in(305);
	for (int i = 0; i < FIXED_SAMPLES; ++i)
	{
		const FReal small = in.Float(-10.0f, 10.0f);
		const FReal large = in.Float(-30000.0f, 30000.0f);
		for (const FReal rad : { small, large })
		{
			EXPECT_NEAR(fixedToDouble(FPmath::sin(rad)), maSin(fixedToDouble(rad)), FIXED_ULP) << fixedToDouble(rad);
			EXPECT_NEAR(fixedToDouble(FPmath::cos(rad)), maCos(fixedToDouble(rad)), FIXED_ULP) << fixedToDouble(rad);
		}
	}
}

// physics positions: the bits of the fixed point operations it uses
TEST(MATH_GOLDEN_TESTS, Fixed)
{
	MathTestInputs in(303);
	MathGoldenHash hash;
	for (int i = 0; i < FIXED_SAMPLES; ++i)
	{
		const FVector3D a = fixedTestPos(in, 8000.0f);
		const FVector3D b = fixedTestPos(in, 8000.0f);
		const Vector3D vel = in.Vec3(50.0f);
		const float dt = in.Float(0.001f, 0.05f);
		const FReal s = in.Float(-150.0f, 150.0f);
		const FReal d = in.Float(0.5f, 100.0f);

		hash.Put(Vector3D(a - b));
		hash.Put(Vector3D(a + vel * dt));
		hash.Put(Vector3D(a * 0.25f));
		hash.Put(float(s * d));
		hash.Put(float(s / d));
		hash.Put(float(s * 0.3f));
		hash.Put(a.x < b.x);
	}
	printf("golden %-20s 0x%08X\n", "Fixed", hash.Hash());
	EXPECT_EQ(hash.Hash(), 0x606E5BFBu);
}

// FPmath: integer functions, the same bits on every platform
TEST(MATH_GOLDEN_TESTS, FixedFunctions)
{
	MathTestInputs in(306);
	MathGoldenHash hash;
	for (int i = 0; i < FIXED_SAMPLES; ++i)
	{
		const FReal angle = in.Float(-1000.0f, 1000.0f);
		const FReal value = in.Float(0.0f, 30000.0f);
		const FReal small = in.Float(-4.0f, 4.0f);

		hash.Put(float(FPmath::sin(angle)));
		hash.Put(float(FPmath::cos(angle)));
		hash.Put(float(FPmath::sqrt(value)));
		hash.Put(float(FPmath::sqrt(small)));
		hash.Put(float(FPmath::floor(small)));
		hash.Put(float(FPmath::ceil(small)));
	}
	printf("golden %-20s 0x%08X\n", "FixedFunctions", hash.Hash());
	EXPECT_EQ(hash.Hash(), 0x40C7A3D5u);
}

#endif // FLOAT_AS_FREAL
