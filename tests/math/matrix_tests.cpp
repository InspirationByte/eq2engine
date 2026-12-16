//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Matrix tests against double precision references
//////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#include "core/core_common.h"
#include "math_test_utils.h"

TEST(MATH_MATRIX_TESTS, MultiplyReference)
{
	MathTestInputs in(21);
	for (int i = 0; i < 200; ++i)
	{
		const Matrix4x4 m = in.Mat4();
		const Matrix4x4 n = in.Mat4();
		const Vector4D v = in.Vec4();
		const Matrix4x4 mn = m * n;
		const Vector4D mv = m * v;

		for (int r = 0; r < 4; ++r)
		{
			double refV = 0.0;
			for (int c = 0; c < 4; ++c)
			{
				double ref = 0.0;
				for (int k = 0; k < 4; ++k)
					ref += double(m.rows[r][k]) * n.rows[k][c];
				EXPECT_NEAR(mn.rows[r][c], ref, 1e-3);
				refV += double(m.rows[r][c]) * v[c];
			}
			EXPECT_NEAR(mv[r], refV, 1e-3);
		}

		const Vector3D mv3 = m * v.xyz();
		for (int r = 0; r < 3; ++r)
			EXPECT_NEAR(mv3[r], double(m.rows[r].x) * v.x + double(m.rows[r].y) * v.y + double(m.rows[r].z) * v.z, 1e-3);
	}
}

TEST(MATH_MATRIX_TESTS, AliasedMultiply)
{
	MathTestInputs in(22);
	const Matrix4x4 m = in.Mat4();
	const Matrix4x4 n = in.Mat4();
	const Matrix4x4 ref = m * n;

	Matrix4x4 a = m;
	a = a * n;
	EXPECT_EQ(memcmp(&a, &ref, sizeof(a)), 0);

	Matrix4x4 b = n;
	b = m * b;
	EXPECT_EQ(memcmp(&b, &ref, sizeof(b)), 0);

	Matrix4x4 c = m;
	c = c * c;
	const Matrix4x4 refSquare = m * m;
	EXPECT_EQ(memcmp(&c, &refSquare, sizeof(c)), 0);
}

TEST(MATH_MATRIX_TESTS, Transpose)
{
	MathTestInputs in(23);
	const Matrix4x4 m = in.Mat4();
	const Matrix4x4 t = maTranspose(m);
	for (int r = 0; r < 4; ++r)
	{
		for (int c = 0; c < 4; ++c)
			EXPECT_EQ(t.rows[r][c], m.rows[c][r]);
	}

	Matrix4x4 a = m;
	a = maTranspose(a);
	EXPECT_EQ(memcmp(&a, &t, sizeof(a)), 0);
}

TEST(MATH_MATRIX_TESTS, Inverse)
{
	MathTestInputs in(24);
	for (int i = 0; i < 200; ++i)
	{
		// well conditioned: identity plus small values
		Matrix4x4 m = in.Mat4() * 0.05f;
		for (int k = 0; k < 4; ++k)
			m.rows[k][k] += 1.0f;

		const Matrix4x4 p = m * !m;
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
				EXPECT_NEAR(p.rows[r][c], r == c ? 1.0f : 0.0f, 1e-5f);
		}

		Matrix3x3 m3 = m.getRotationComponent();
		const Matrix3x3 p3 = m3 * !m3;
		for (int r = 0; r < 3; ++r)
		{
			for (int c = 0; c < 3; ++c)
				EXPECT_NEAR(p3.rows[r][c], r == c ? 1.0f : 0.0f, 1e-5f);
		}
	}
}

TEST(MATH_MATRIX_TESTS, InverseSingular)
{
	// a degenerate matrix has no inverse: the result is not finite
	const Matrix4x4 m(
		1.0f, 2.0f, 3.0f, 4.0f,
		2.0f, 4.0f, 6.0f, 8.0f,
		0.0f, 1.0f, 0.0f, 1.0f,
		0.0f, 0.0f, 0.0f, 1.0f);
	const Matrix4x4 inv = !m;
	bool finite = true;
	for (int r = 0; r < 4; ++r)
		finite = finite && maIsFinite(inv.rows[r]);
	EXPECT_FALSE(finite);
}

TEST(MATH_MATRIX_TESTS, Translation)
{
	const Matrix4x4 t = maTranslate(Vector3D(1.0f, 2.0f, 3.0f));
	EXPECT_EQ(t * Vector4D(1.0f, 1.0f, 1.0f, 0.0f), Vector4D(1.0f, 1.0f, 1.0f, 0.0f));
	EXPECT_EQ(t * Vector4D(1.0f), Vector4D(2.0f, 3.0f, 4.0f, 1.0f));
}
