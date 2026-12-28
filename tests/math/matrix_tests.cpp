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
		const maMat4 m = in.Mat4();
		const maMat4 n = in.Mat4();
		const maVec4 v = in.Vec4();
		const maMat4 mn = m * n;
		const maVec4 mv = m * v;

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

		const maVec3 mv3 = m * v.xyz();
		for (int r = 0; r < 3; ++r)
			EXPECT_NEAR(mv3[r], double(m.rows[r].x) * v.x + double(m.rows[r].y) * v.y + double(m.rows[r].z) * v.z, 1e-3);
	}
}

TEST(MATH_MATRIX_TESTS, AliasedMultiply)
{
	MathTestInputs in(22);
	const maMat4 m = in.Mat4();
	const maMat4 n = in.Mat4();
	const maMat4 ref = m * n;

	maMat4 a = m;
	a = a * n;
	EXPECT_EQ(memcmp(&a, &ref, sizeof(a)), 0);

	maMat4 b = n;
	b = m * b;
	EXPECT_EQ(memcmp(&b, &ref, sizeof(b)), 0);

	maMat4 c = m;
	c = c * c;
	const maMat4 refSquare = m * m;
	EXPECT_EQ(memcmp(&c, &refSquare, sizeof(c)), 0);
}

TEST(MATH_MATRIX_TESTS, Transpose)
{
	MathTestInputs in(23);
	const maMat4 m = in.Mat4();
	const maMat4 t = maTranspose(m);
	for (int r = 0; r < 4; ++r)
	{
		for (int c = 0; c < 4; ++c)
			EXPECT_EQ(t.rows[r][c], m.rows[c][r]);
	}

	maMat4 a = m;
	a = maTranspose(a);
	EXPECT_EQ(memcmp(&a, &t, sizeof(a)), 0);
}

TEST(MATH_MATRIX_TESTS, Inverse)
{
	MathTestInputs in(24);
	for (int i = 0; i < 200; ++i)
	{
		// well conditioned: identity plus small values
		maMat4 m = in.Mat4() * 0.05f;
		for (int k = 0; k < 4; ++k)
			m.rows[k][k] += 1.0f;

		const maMat4 p = m * !m;
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
				EXPECT_NEAR(p.rows[r][c], r == c ? 1.0f : 0.0f, 1e-5f);
		}

		maMat3 m3 = m.getRotationComponent();
		const maMat3 p3 = m3 * !m3;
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
	const maMat4 m(
		1.0f, 2.0f, 3.0f, 4.0f,
		2.0f, 4.0f, 6.0f, 8.0f,
		0.0f, 1.0f, 0.0f, 1.0f,
		0.0f, 0.0f, 0.0f, 1.0f);
	const maMat4 inv = !m;
	bool finite = true;
	for (int r = 0; r < 4; ++r)
		finite = finite && maIsFinite(inv.rows[r]);
	EXPECT_FALSE(finite);
}

TEST(MATH_MATRIX_TESTS, Translation)
{
	const maMat4 t = maTranslate(maVec3(1.0f, 2.0f, 3.0f));
	EXPECT_EQ(t * maVec4(1.0f, 1.0f, 1.0f, 0.0f), maVec4(1.0f, 1.0f, 1.0f, 0.0f));
	EXPECT_EQ(t * maVec4(1.0f), maVec4(2.0f, 3.0f, 4.0f, 1.0f));
}

static void matrixTestProject(const maMat4& proj, const maVec3& point, const maVec3& expected)
{
	const maVec4 clip = proj * maVec4(point, 1.0f);
	const maVec3 ndc = clip.xyz() / clip.w;
	for (int i = 0; i < 3; ++i)
		EXPECT_NEAR(ndc[i], expected[i], 1e-4f) << "axis " << i << " of the point " << point.x << " " << point.y << " " << point.z;
}

TEST(MATH_MATRIX_TESTS, PerspectiveDepth)
{
	const float zNear = 0.5f;
	const float zFar = 100.0f;

	// reversed depth, 45 degrees to the sides
	const maMat4 projections[] = {
		maPerspectiveMatrix(maDeg2Rad(90.0f), zNear, zFar),
		maPerspectiveMatrixX(maDeg2Rad(90.0f), 100, 100, zNear, zFar),
		maPerspectiveMatrixY(maDeg2Rad(90.0f), 100, 100, zNear, zFar)
	};
	for (const maMat4& proj : projections)
	{
		matrixTestProject(proj, maVec3(zNear, -zNear, zNear), maVec3(1.0f, -1.0f, 1.0f));
		matrixTestProject(proj, maVec3(-zFar, zFar, zFar), maVec3(-1.0f, 1.0f, 0.0f));
	}

	// 200x100: X takes the double angle tangent of Y
	matrixTestProject(maPerspectiveMatrixY(maDeg2Rad(90.0f), 200, 100, zNear, zFar), maVec3(2.0f, 1.0f, 1.0f) * zNear, maVec3(1.0f));
	matrixTestProject(maPerspectiveMatrixX(maDeg2Rad(90.0f), 200, 100, zNear, zFar), maVec3(1.0f, 0.5f, 1.0f) * zNear, maVec3(1.0f));
}

struct MatrixTestOrthoBox
{
	float left, right, top, bottom, zNear, zFar;
};

// the ones around zero hide wrong signs of the translation
static constexpr MatrixTestOrthoBox s_matrixTestOrthoBoxes[] = {
	{ -4.0f, 4.0f, -2.0f, 2.0f, -8.0f, 8.0f },
	{ -1.0f, 3.0f, -2.0f, 6.0f, 1.0f, 9.0f },
	{ 5.0f, 7.0f, 10.0f, 30.0f, -3.0f, 1.0f },
	{ 0.0f, 640.0f, 480.0f, 0.0f, 0.0f, 1.0f },		// Y down
	{ -100.0f, 100.0f, -100.0f, 100.0f, 2500.0f, -700.0f },	// shadow map, Z grows to the sun
};

TEST(MATH_MATRIX_TESTS, OrthoRendering)
{
	for (const MatrixTestOrthoBox& b : s_matrixTestOrthoBoxes)
	{
		const maMat4 proj = maOrthoMatrixR(b.left, b.right, b.top, b.bottom, b.zNear, b.zFar);
		matrixTestProject(proj, maVec3(b.left, b.top, b.zNear), maVec3(-1.0f, -1.0f, 1.0f));
		matrixTestProject(proj, maVec3(b.right, b.bottom, b.zFar), maVec3(1.0f, 1.0f, 0.0f));
		matrixTestProject(proj, maVec3(b.left + b.right, b.top + b.bottom, b.zNear + b.zFar) * 0.5f, maVec3(0.0f, 0.0f, 0.5f));
	}
}

TEST(MATH_MATRIX_TESTS, OrthoComputations)
{
	for (const MatrixTestOrthoBox& b : s_matrixTestOrthoBoxes)
	{
		const maMat4 proj = maOrthoMatrix(b.left, b.right, b.top, b.bottom, b.zNear, b.zFar);
		matrixTestProject(proj, maVec3(b.left, b.top, -b.zNear), maVec3(-1.0f, -1.0f, -1.0f));
		matrixTestProject(proj, maVec3(b.right, b.bottom, -b.zFar), maVec3(1.0f, 1.0f, 1.0f));
		matrixTestProject(proj, maVec3(b.left + b.right, b.top + b.bottom, -(b.zNear + b.zFar)) * 0.5f, maVec3(0.0f));
	}
}

TEST(MATH_MATRIX_TESTS, Projection2DScreen)
{
	const maMat4 proj = maProjection2DScreen(640.0f, 480.0f);
	matrixTestProject(proj, maVec3(0.0f, 0.0f, 0.5f), maVec3(-1.0f, 1.0f, 0.5f));
	matrixTestProject(proj, maVec3(640.0f, 480.0f, 0.5f), maVec3(1.0f, -1.0f, 0.5f));
}
