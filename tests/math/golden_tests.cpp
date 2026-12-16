//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Bit-exact results of the math library on seeded inputs.
//				Physics and replays depend on every bit: an optimization must keep
//				these hashes. A hash changes only with an intended change of results;
//				then update the expected value and say so in the commit message.
//				No trigonometry here: the C runtimes differ in sin, cos and acos.
//////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#include "core/core_common.h"
#include "math_test_utils.h"

static constexpr int GOLDEN_SAMPLES = 512;

static void goldenCheck(const char* name, const MathGoldenHash& hash, uint32 expected)
{
	const uint32 actual = hash.Hash();
	printf("golden %-20s 0x%08X\n", name, actual);
	EXPECT_EQ(actual, expected) << name;
}

// camera frustum built without trigonometry
static Matrix4x4 goldenViewProjection(MathTestInputs& in)
{
	const Matrix4x4 proj(
		1.2f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.6f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0002f, -0.20002f,
		0.0f, 0.0f, 1.0f, 0.0f);

	const Vector3D forward = maNormalize(in.Vec3());
	const Vector3D right = maNormalize(maCross(vec3_up, forward));
	const Vector3D up = maCross(forward, right);
	const Vector3D pos = in.Vec3(5.0f);

	const Matrix4x4 view(
		Vector4D(right, -maDot(right, pos)),
		Vector4D(up, -maDot(up, pos)),
		Vector4D(forward, -maDot(forward, pos)),
		Vector4D(0.0f, 0.0f, 0.0f, 1.0f));

	return proj * view;
}

//-------------------------------------------------------------------------------------------------

TEST(MATH_GOLDEN_TESTS, Vector3Arith)
{
	MathTestInputs in(101);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		const Vector3D a = in.Vec3();
		const Vector3D b = in.Vec3();
		const float s = in.Float();
		hash.Put(a + b);
		hash.Put(a - b);
		hash.Put(a * b);
		hash.Put(a * s);
		hash.Put(-a);
		hash.Put(maLerp(a, b, s));
	}
	goldenCheck("Vector3Arith", hash, 0xAD585B41u);
}

TEST(MATH_GOLDEN_TESTS, Vector3Div)
{
	MathTestInputs in(102);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		Vector3D a = in.Vec3();
		const float s = in.Float();
		hash.Put(a / s);
		hash.Put(a / 3);
		a /= s;
		hash.Put(a);
		hash.Put(Vector2D(a.x, a.y) / s);
	}
	goldenCheck("Vector3Div", hash, 0x599F2936u);
}

TEST(MATH_GOLDEN_TESTS, Vector3Products)
{
	MathTestInputs in(103);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		const Vector3D a = in.Vec3();
		const Vector3D b = in.Vec3();
		hash.Put(maDot(a, b));
		hash.Put(maCross(a, b));
		hash.Put(maReflect(a, b));
	}
	goldenCheck("Vector3Products", hash, 0xF2132FB5u);
}

TEST(MATH_GOLDEN_TESTS, Vector3Length)
{
	MathTestInputs in(104);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		const Vector3D a = in.Vec3();
		const Vector3D b = in.Vec3();
		hash.Put(maLength(a));
		hash.Put(maLengthSqr(a));
		hash.Put(maDistance(a, b));
		hash.Put(maNormalize(a));
		hash.Put(maFastNormalize(a));
		hash.Put(maLength(Vector2D(a.x, a.y)));
		hash.Put(maNormalize(Vector2D(a.x, a.y)));

		Vector3D c = b;
		hash.Put(maNormalizeSelf(c));
		hash.Put(c);
	}
	goldenCheck("Vector3Length", hash, 0x38425C93u);
}

TEST(MATH_GOLDEN_TESTS, Vector4Arith)
{
	MathTestInputs in(105);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		const Vector4D a = in.Vec4();
		const Vector4D b = in.Vec4();
		const float s = in.Float();
		hash.Put(a + b);
		hash.Put(a - b);
		hash.Put(a * b);
		hash.Put(a * s);
		hash.Put(s * a);
		hash.Put(-a);
		hash.Put(maDot(a, b));
		hash.Put(maLength(a));
		hash.Put(maNormalize(a));
		hash.Put(maLerp(a, b, s));

		Vector4D c = a;
		c += b;
		c -= a * s;
		c *= b;
		c *= s;
		hash.Put(c);
	}
	goldenCheck("Vector4Arith", hash, 0x3182D3E0u);
}

TEST(MATH_GOLDEN_TESTS, Vector4Div)
{
	MathTestInputs in(106);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		Vector4D a = in.Vec4();
		const float s = in.Float();
		hash.Put(a / s);
		a /= s;
		hash.Put(a);
	}
	goldenCheck("Vector4Div", hash, 0x31740D8Au);
}

TEST(MATH_GOLDEN_TESTS, Matrix4Mul)
{
	MathTestInputs in(201);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		const Matrix4x4 m = in.Mat4();
		const Matrix4x4 n = in.Mat4();
		hash.Put(m * n);
	}
	goldenCheck("Matrix4Mul", hash, 0x0FAB74EFu);
}

TEST(MATH_GOLDEN_TESTS, Matrix4Vector)
{
	MathTestInputs in(202);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		const Matrix4x4 m = in.Mat4();
		const Vector4D v = in.Vec4();
		hash.Put(m * v);
		hash.Put(m * v.xyz());
		hash.Put(maTransformPoint(v.xyz(), m));
		hash.Put(m * in.Float());
	}
	goldenCheck("Matrix4Vector", hash, 0x692D2C1Fu);
}

TEST(MATH_GOLDEN_TESTS, Matrix4Inverse)
{
	MathTestInputs in(203);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
		hash.Put(!in.Mat4());
	goldenCheck("Matrix4Inverse", hash, 0xC4BD43ACu);
}

TEST(MATH_GOLDEN_TESTS, Matrix4Transpose)
{
	MathTestInputs in(204);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
		hash.Put(maTranspose(in.Mat4()));
	goldenCheck("Matrix4Transpose", hash, 0x8B2E82BFu);
}

TEST(MATH_GOLDEN_TESTS, Matrix3)
{
	MathTestInputs in(205);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		const Matrix3x3 m = in.Mat3();
		const Matrix3x3 n = in.Mat3();
		const Vector3D v = in.Vec3();
		hash.Put(m * n);
		hash.Put(m * v);
		hash.Put(!m);
		hash.Put(maTranspose(m));
	}
	goldenCheck("Matrix3", hash, 0x92CAA4DBu);
}

TEST(MATH_GOLDEN_TESTS, QuaternionMul)
{
	MathTestInputs in(301);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		const Quaternion q = in.Quat();
		const Quaternion p = in.Quat();
		hash.Put(q * p);
		hash.Put(p * q);
	}
	goldenCheck("QuaternionMul", hash, 0xF5CA1010u);
}

TEST(MATH_GOLDEN_TESTS, QuaternionOps)
{
	MathTestInputs in(302);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		const Quaternion q = in.Quat();
		const Quaternion p = in.Quat();
		const Vector3D v = in.Vec3();
		const float s = in.Float();
		hash.Put(maRotateVector(v, q));
		hash.Put(v * q);
		hash.Put(!q);
		hash.Put(-q);
		hash.Put(q + p);
		hash.Put(q - p);
		hash.Put(q * s);
		hash.Put(s * q);
		hash.Put(maLength(q));
		hash.Put(maInverse(q));
		hash.Put(Matrix3x3(q));
		hash.Put(Matrix4x4(q));

		Quaternion r(in.Vec4());
		r.normalize();
		hash.Put(r);

		Quaternion t = q;
		t += p;
		t -= q * s;
		t *= s;
		hash.Put(t);
	}
	goldenCheck("QuaternionOps", hash, 0x45BC52A8u);
}

TEST(MATH_GOLDEN_TESTS, QuaternionDiv)
{
	MathTestInputs in(303);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		Quaternion q = in.Quat();
		const float s = in.Float();
		hash.Put(q / s);
		q /= s;
		hash.Put(q);
	}
	goldenCheck("QuaternionDiv", hash, 0x64597852u);
}

TEST(MATH_GOLDEN_TESTS, Plane)
{
	MathTestInputs in(401);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		const Vector4D e = in.Vec4();
		const Vector3D v0 = in.Vec3();
		const Vector3D v1 = in.Vec3();
		const Vector3D v2 = in.Vec3();
		const Plane pl(e.x, e.y, e.z, e.w);
		hash.Put(pl);
		hash.Put(Plane(e.x, e.y, e.z, e.w, true));
		hash.Put(Plane(v0, v1, v2));
		hash.Put(Plane(v0, v1, v2, true));
		hash.Put(pl.Distance(v0));
	}
	goldenCheck("Plane", hash, 0x5122E219u);
}

TEST(MATH_GOLDEN_TESTS, Frustum)
{
	MathTestInputs in(402);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES / 8; ++i)
	{
		Volume frustum;
		frustum.LoadAsFrustum(goldenViewProjection(in));
		for (const Plane& pl : frustum.GetPlanes())
			hash.Put(pl);
	}
	goldenCheck("Frustum", hash, 0xA03B1265u);
}

// boxes, spheres and points around the camera, about half of them visible
TEST(MATH_GOLDEN_TESTS, VolumeTests)
{
	MathTestInputs in(403);
	MathGoldenHash hash;
	int numInside = 0;
	int numTests = 0;
	for (int i = 0; i < GOLDEN_SAMPLES / 8; ++i)
	{
		Volume frustum;
		frustum.LoadAsFrustum(goldenViewProjection(in));

		for (int j = 0; j < 32; ++j)
		{
			const BoundingBox box = in.Box(20.0f, 8.0f);
			const Vector3D point = in.Vec3(20.0f);
			const float radius = in.Float(0.0f, 4.0f);

			const bool boxInside = frustum.IsBoxInside(box);
			hash.Put(boxInside);
			hash.Put(frustum.IsBoxInside(box.minPoint.x, box.maxPoint.x, box.minPoint.y, box.maxPoint.y, box.minPoint.z, box.maxPoint.z));
			// unsorted corners, as DebugOverlay passes line ends
			hash.Put(frustum.IsBoxInside(box.maxPoint, box.minPoint));
			hash.Put(Volume::IsBoxInside(frustum.GetPlanes(), box.minPoint, point));
			hash.Put(frustum.IsSphereInside(point, radius));
			hash.Put(frustum.IsPointInside(point));
			hash.Put(frustum.IsTriangleInside(box.minPoint, box.maxPoint, point));

			numInside += boxInside ? 1 : 0;
			++numTests;
		}
	}

	EXPECT_GT(numInside, numTests / 10);
	EXPECT_LT(numInside, numTests * 9 / 10);
	goldenCheck("VolumeTests", hash, 0x4F12E03Fu);
}

TEST(MATH_GOLDEN_TESTS, VolumeBoxEps)
{
	MathTestInputs in(404);
	MathGoldenHash hash;
	for (int i = 0; i < GOLDEN_SAMPLES / 8; ++i)
	{
		Volume frustum;
		frustum.LoadAsFrustum(goldenViewProjection(in));

		for (int j = 0; j < 32; ++j)
		{
			const BoundingBox box = in.Box(20.0f, 8.0f);
			const float eps = in.Float(0.0f, 2.0f);
			hash.Put(frustum.IsBoxInside(box, eps));
			hash.Put(frustum.IsBoxInside(box.minPoint, box.maxPoint, eps));
			hash.Put(frustum.IsBoxInside(box.minPoint.x, box.maxPoint.x, box.minPoint.y, box.maxPoint.y, box.minPoint.z, box.maxPoint.z, eps));
		}
	}
	goldenCheck("VolumeBoxEps", hash, 0x0914AF2Au);
}

TEST(MATH_GOLDEN_TESTS, BoundingBox)
{
	MathTestInputs in(501);
	MathGoldenHash hash;
	Vector3D points[16];
	for (int i = 0; i < GOLDEN_SAMPLES; ++i)
	{
		for (Vector3D& p : points)
			p = in.Vec3();

		BoundingBox box;
		box.AddVertices(points, elementsOf(points));
		hash.Put(box);

		BoundingBox strided;
		strided.AddVertices(points, elementsOf(points) / 2, sizeof(points[0]), sizeof(points[0]) * 2);
		hash.Put(strided);

		const BoundingBox other = in.Box();
		const Vector3D point = in.Vec3();
		const Vector3D dir = in.Vec3();
		hash.Put(box.Intersects(other));
		hash.Put(box.Contains(point));
		hash.Put(box.FullyInside(other));
		hash.Put(box.IntersectsSphere(point, in.Float(0.0f, 5.0f)));
		hash.Put(box.GetCenter());
		hash.Put(box.GetSize());

		float tnear = 0.0f;
		float tfar = 0.0f;
		hash.Put(other.IntersectsRay(point, dir, tnear, tfar));
		hash.Put(tnear);
		hash.Put(tfar);

		box.Merge(other);
		hash.Put(box);
	}
	goldenCheck("BoundingBox", hash, 0x93FD3EC7u);
}
