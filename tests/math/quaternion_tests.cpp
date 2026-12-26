//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Quaternion tests against matrix and double precision references
//////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#include "core/core_common.h"
#include "math_test_utils.h"

static constexpr float QUAT_TEST_EPS = 1e-5f;

static double quatTestDot(const maQuat& a, const maQuat& b)
{
	return double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z + double(a.w) * b.w;
}

TEST(MATH_QUATERNION_TESTS, MultiplyMatchesMatrices)
{
	MathTestInputs in(31);
	for (int i = 0; i < 500; ++i)
	{
		const maQuat q = in.Quat();
		const maQuat p = in.Quat();
		const maVec3 v = in.Vec3();

		// composition: (q * p) rotates as Matrix(q) * Matrix(p)
		const maVec3 byQuat = maRotateVector(v, q * p);
		const maVec3 byMatrix = maMat3(q) * (maMat3(p) * v);
		EXPECT_TRUE(maSimilar(byQuat, byMatrix, 1e-4f)) << i;

		EXPECT_TRUE(maSimilar(maRotateVector(v, q), maMat3(q) * v, 1e-4f)) << i;
		EXPECT_NEAR(maLength(q * p), 1.0f, QUAT_TEST_EPS);
	}
}

TEST(MATH_QUATERNION_TESTS, ConjugateInverse)
{
	MathTestInputs in(32);
	for (int i = 0; i < 500; ++i)
	{
		const maQuat q = in.Quat();
		const maQuat id = q * !q;
		EXPECT_NEAR(id.w, 1.0f, QUAT_TEST_EPS);
		EXPECT_NEAR(id.x, 0.0f, QUAT_TEST_EPS);
		EXPECT_NEAR(id.y, 0.0f, QUAT_TEST_EPS);
		EXPECT_NEAR(id.z, 0.0f, QUAT_TEST_EPS);
		EXPECT_TRUE(maSimilar(maInverse(q), !q, QUAT_TEST_EPS));

		const maVec3 v = in.Vec3();
		EXPECT_TRUE(maSimilar(maRotateVector(maRotateVector(v, q), !q), v, 1e-4f));
	}
}

TEST(MATH_QUATERNION_TESTS, Normalize)
{
	maQuat q(2.0f, 0.0f, 0.0f, 0.0f);
	q.normalize();
	EXPECT_EQ(q.w, 1.0f);

	// a zero quaternion becomes the identity
	maQuat zero(0.0f, 0.0f, 0.0f, 0.0f);
	zero.normalize();
	EXPECT_TRUE(maSimilar(zero, qidentity, 1e-6f));

	MathTestInputs in(33);
	for (int i = 0; i < 500; ++i)
	{
		maQuat r(in.Vec4());
		r.normalize();
		EXPECT_NEAR(maLength(r), 1.0f, QUAT_TEST_EPS);
	}
}

TEST(MATH_QUATERNION_TESTS, Divide)
{
	const maQuat q(1.0f, 2.0f, -3.0f, 4.0f);
	const maQuat d = q / 4.0f;
	EXPECT_EQ(d.w, 0.25f);
	EXPECT_EQ(d.x, 0.5f);
	EXPECT_EQ(d.y, -0.75f);
	EXPECT_EQ(d.z, 1.0f);

	maQuat e = q;
	e /= 3.0f;
	EXPECT_NEAR(e.y, -1.0f, 1e-6f);
}

TEST(MATH_QUATERNION_TESTS, SlerpEndpoints)
{
	MathTestInputs in(34);
	for (int i = 0; i < 500; ++i)
	{
		const maQuat q0 = in.Quat();
		const maQuat q1 = in.Quat();

		// the same rotation at the ends (q1 may come back negated)
		EXPECT_NEAR(maAbs(quatTestDot(maSlerp(q0, q1, 0.0f), q0)), 1.0, 1e-5);
		EXPECT_NEAR(maAbs(quatTestDot(maSlerp(q0, q1, 1.0f), q1)), 1.0, 1e-5);

		// unit length and constant angular speed: the half angle at t = 0.5
		const maQuat mid = maSlerp(q0, q1, 0.5f);
		EXPECT_NEAR(maLength(mid), 1.0f, 1e-5f);
		EXPECT_NEAR(maAbs(quatTestDot(mid, q0)), maAbs(quatTestDot(mid, q1)), 1e-5);
	}
}

TEST(MATH_QUATERNION_TESTS, SlerpReference)
{
	MathTestInputs in(35);
	for (int i = 0; i < 500; ++i)
	{
		const maQuat q0 = in.Quat();
		maQuat q1 = in.Quat();
		const float t = in.Float(0.0f, 1.0f);

		double cosTheta = quatTestDot(q0, q1);
		double sign = 1.0;
		if (cosTheta < 0.0)
		{
			cosTheta = -cosTheta;
			sign = -1.0;
		}
		if (cosTheta > 1.0 - 1e-4)
			continue;

		const double theta = maAcos(cosTheta);
		const double s0 = maSin((1.0 - t) * theta) / maSin(theta);
		const double s1 = sign * maSin(t * theta) / maSin(theta);

		const maQuat r = maSlerp(q0, q1, t);
		EXPECT_NEAR(r.w, s0 * q0.w + s1 * q1.w, 1e-5);
		EXPECT_NEAR(r.x, s0 * q0.x + s1 * q1.x, 1e-5);
		EXPECT_NEAR(r.y, s0 * q0.y + s1 * q1.y, 1e-5);
		EXPECT_NEAR(r.z, s0 * q0.z + s1 * q1.z, 1e-5);
	}
}

TEST(MATH_QUATERNION_TESTS, SlerpCloseAndOpposite)
{
	const maQuat q(0.5f, 0.5f, 0.5f, 0.5f);

	// the same quaternion slightly longer than 1, as after a half conversion
	const maQuat longer = q * 1.0001f;
	const maQuat a = maSlerp(q, longer, 0.5f);
	EXPECT_TRUE(q.isValid() && a.isValid());
	EXPECT_NEAR(maLength(a), 1.0f, 1e-5f);

	// the negated quaternion is the same rotation: no pass through zero
	const maQuat b = maSlerp(q, -q, 0.5f);
	EXPECT_TRUE(b.isValid());
	EXPECT_NEAR(maLength(b), 1.0f, 1e-5f);
	EXPECT_NEAR(maAbs(quatTestDot(b, q)), 1.0, 1e-5);
}
