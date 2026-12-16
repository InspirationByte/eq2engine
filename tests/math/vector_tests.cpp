//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Scalar and vector math tests against double precision references
//////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#include "core/core_common.h"
#include "math_test_utils.h"

static constexpr float VEC_TEST_EPS = 1e-5f;

TEST(MATH_SCALAR_TESTS, IsFinite)
{
	const float inf = INFINITY;
	const float nan = NAN;

	EXPECT_TRUE(maIsFinite(0.0f));
	EXPECT_TRUE(maIsFinite(-FLT_MAX));
	EXPECT_TRUE(maIsFinite(FLT_MIN * 0.5f));
	EXPECT_FALSE(maIsFinite(inf));
	EXPECT_FALSE(maIsFinite(-inf));
	EXPECT_FALSE(maIsFinite(nan));
	EXPECT_FALSE(maIsFinite(static_cast<double>(nan)));
	EXPECT_TRUE(maIsFinite(1e300));

	EXPECT_TRUE(maIsNan(nan));
	EXPECT_FALSE(maIsNan(inf));

	EXPECT_TRUE(maIsFinite(Vector3D(1.0f, 2.0f, 3.0f)));
	EXPECT_FALSE(maIsFinite(Vector3D(1.0f, nan, 3.0f)));
	EXPECT_FALSE(maIsFinite(Vector4D(1.0f, 2.0f, 3.0f, inf)));
	EXPECT_FALSE(maIsValid(Vector3D(nan)));
	EXPECT_TRUE(maIsValid(Vector3D(inf)));
}

TEST(MATH_SCALAR_TESTS, Sqrt)
{
	EXPECT_EQ(maSqrt(4.0f), 2.0f);
	EXPECT_EQ(maSqrt(0.0f), 0.0f);
	EXPECT_EQ(maSqrt(2.0), sqrt(2.0));
	EXPECT_TRUE(maIsNan(maSqrt(-1.0f)));

	// the same bits as sqrtf
	MathTestInputs in(11);
	for (int i = 0; i < 1000; ++i)
	{
		const float x = in.Float(0.0f, 1000.0f);
		EXPECT_EQ(maSqrt(x), sqrtf(x));
	}
}

TEST(MATH_SCALAR_TESTS, RsqrtfError)
{
	// fast inverse square root: one Newton step, below 0.2% error
	for (float x = 0.01f; x < 1000.0f; x *= 1.37f)
		EXPECT_NEAR(maRsqrt(x) * maSqrt(x), 1.0f, 0.002f) << x;
}

TEST(MATH_VECTOR_TESTS, DotCrossReference)
{
	MathTestInputs in(12);
	for (int i = 0; i < 1000; ++i)
	{
		const Vector3D a = in.Vec3();
		const Vector3D b = in.Vec3();

		const double refDot = double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z;
		EXPECT_NEAR(maDot(a, b), refDot, 1e-4);

		const Vector3D c = maCross(a, b);
		EXPECT_NEAR(c.x, double(a.y) * b.z - double(a.z) * b.y, 1e-4);
		EXPECT_NEAR(c.y, double(a.z) * b.x - double(a.x) * b.z, 1e-4);
		EXPECT_NEAR(c.z, double(a.x) * b.y - double(a.y) * b.x, 1e-4);

		// perpendicular to both
		EXPECT_NEAR(maDot(c, a), 0.0f, 1e-2f);
		EXPECT_NEAR(maDot(c, b), 0.0f, 1e-2f);
	}
}

TEST(MATH_VECTOR_TESTS, LengthNormalize)
{
	MathTestInputs in(13);
	for (int i = 0; i < 1000; ++i)
	{
		const Vector3D a = in.Vec3();
		const double refLen = maSqrt(double(a.x) * a.x + double(a.y) * a.y + double(a.z) * a.z);
		EXPECT_NEAR(maLength(a), refLen, refLen * 1e-6);
		EXPECT_NEAR(maLength(maNormalize(a)), 1.0f, VEC_TEST_EPS);
		EXPECT_NEAR(maLength(maFastNormalize(a)), 1.0f, 0.002f);

		Vector3D b = a;
		EXPECT_EQ(maNormalizeSelf(b), maLength(a));
		EXPECT_TRUE(maSimilar(b, maNormalize(a), VEC_TEST_EPS));

		const Vector4D c = in.Vec4();
		EXPECT_NEAR(maLength(maNormalize(c)), 1.0f, VEC_TEST_EPS);
	}

	// a zero vector has no direction
	EXPECT_EQ(maLength(vec3_zero), 0.0f);
	EXPECT_FALSE(maIsValid(maNormalize(vec3_zero)));
}

TEST(MATH_VECTOR_TESTS, DoubleVectorPrecision)
{
	// double vectors keep double precision: 1 + 5e-11 is 1.0f in float
	const TVec2D<double> v(1.0, 1e-5);
	EXPECT_GT(maLength(v), 1.0);
	EXPECT_NEAR(maLength(v) - 1.0, 5e-11, 1e-15);
	EXPECT_NEAR(maDistance(TVec3D<double>(0.0), TVec3D<double>(1.0, 1e-5, 0.0)) - 1.0, 5e-11, 1e-15);
	EXPECT_NEAR(maNormalize(TVec3D<double>(3.0, 4.0, 0.0)).x, 0.6, 1e-15);
}

TEST(MATH_VECTOR_TESTS, DivideByScalar)
{
	MathTestInputs in(14);
	for (int i = 0; i < 1000; ++i)
	{
		const Vector3D a = in.Vec3();
		const float s = in.Float(0.5f, 10.0f);
		// within 2 ulp: the reciprocal rounds once more than the division
		const Vector3D d = a / s;
		EXPECT_NEAR(d.x, double(a.x) / s, maAbs(d.x) * 2.4e-7);
		EXPECT_NEAR(d.y, double(a.y) / s, maAbs(d.y) * 2.4e-7);
		EXPECT_NEAR(d.z, double(a.z) / s, maAbs(d.z) * 2.4e-7);

		const Vector4D b = in.Vec4();
		const Vector4D e = b / s;
		EXPECT_NEAR(e.w, double(b.w) / s, maAbs(e.w) * 2.4e-7);
	}

	// integer vectors divide as integers
	EXPECT_EQ(IVector3D(7, -7, 9) / 2, IVector3D(3, -3, 4));
	IVector2D iv(9, 5);
	iv /= 2;
	EXPECT_EQ(iv, IVector2D(4, 2));
}

TEST(MATH_VECTOR_TESTS, Vector4Ops)
{
	const Vector4D a(1.0f, -2.0f, 3.0f, -4.0f);
	const Vector4D b(0.5f, 4.0f, -1.0f, 2.0f);
	EXPECT_EQ(a + b, Vector4D(1.5f, 2.0f, 2.0f, -2.0f));
	EXPECT_EQ(a - b, Vector4D(0.5f, -6.0f, 4.0f, -6.0f));
	EXPECT_EQ(a * b, Vector4D(0.5f, -8.0f, -3.0f, -8.0f));
	EXPECT_EQ(a * 2.0f, Vector4D(2.0f, -4.0f, 6.0f, -8.0f));
	EXPECT_EQ(-a, Vector4D(-1.0f, 2.0f, -3.0f, 4.0f));
	EXPECT_EQ(maDot(a, b), 0.5f - 8.0f - 3.0f - 8.0f);
}
