//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Plane, bounding box and volume tests, boundaries included
//////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#include "core/core_common.h"
#include "math_test_utils.h"

// the box from -1 to 1 as a volume: planes face inwards
static Volume geomTestUnitVolume()
{
	Volume volume;
	volume.SetupPlane(Plane(1.0f, 0.0f, 0.0f, 1.0f, true), 0);
	volume.SetupPlane(Plane(-1.0f, 0.0f, 0.0f, 1.0f, true), 1);
	volume.SetupPlane(Plane(0.0f, 1.0f, 0.0f, 1.0f, true), 2);
	volume.SetupPlane(Plane(0.0f, -1.0f, 0.0f, 1.0f, true), 3);
	volume.SetupPlane(Plane(0.0f, 0.0f, 1.0f, 1.0f, true), 4);
	volume.SetupPlane(Plane(0.0f, 0.0f, -1.0f, 1.0f, true), 5);
	return volume;
}

TEST(MATH_PLANE_TESTS, DistanceClassify)
{
	const Plane pl(Vector3D(0.0f, 2.0f, 0.0f), -2.0f, true);
	EXPECT_EQ(pl.normal, Vector3D(0.0f, 1.0f, 0.0f));
	EXPECT_EQ(pl.offset, -1.0f);
	EXPECT_EQ(pl.Distance(Vector3D(5.0f, 3.0f, -2.0f)), 2.0f);
	EXPECT_EQ(pl.ClassifyPoint(Vector3D(0.0f, 2.0f, 0.0f)), CP_FRONT);
	EXPECT_EQ(pl.ClassifyPoint(Vector3D(0.0f, 0.0f, 0.0f)), CP_BACK);
	EXPECT_EQ(pl.ClassifyPoint(Vector3D(0.0f, 1.0f, 0.0f)), CP_ONPLANE);

	// counter-clockwise points seen from the front
	const Plane tri(Vector3D(0.0f, 0.0f, 0.0f), Vector3D(1.0f, 0.0f, 0.0f), Vector3D(0.0f, 0.0f, 1.0f), true);
	EXPECT_NEAR(maAbs(tri.normal.y), 1.0f, 1e-6f);
	EXPECT_EQ(tri.Distance(vec3_zero), 0.0f);
}

TEST(MATH_VOLUME_TESTS, Boundaries)
{
	const Volume volume = geomTestUnitVolume();

	EXPECT_TRUE(volume.IsPointInside(vec3_zero));
	// a point on a plane is outside
	EXPECT_FALSE(volume.IsPointInside(Vector3D(1.0f, 0.0f, 0.0f)));
	EXPECT_FALSE(volume.IsPointInside(Vector3D(0.0f, 0.0f, 2.0f)));

	// a sphere touching a plane from outside is outside
	EXPECT_TRUE(volume.IsSphereInside(Vector3D(1.5f, 0.0f, 0.0f), 0.75f));
	EXPECT_FALSE(volume.IsSphereInside(Vector3D(1.5f, 0.0f, 0.0f), 0.5f));
	EXPECT_FALSE(volume.IsSphereInside(Vector3D(1.5f, 0.0f, 0.0f), 0.25f));

	// a box touching a plane from outside is outside, a crossing box is inside
	EXPECT_FALSE(volume.IsBoxInside(Vector3D(1.0f, -1.0f, -1.0f), Vector3D(2.0f, 1.0f, 1.0f)));
	EXPECT_TRUE(volume.IsBoxInside(Vector3D(0.9f, -1.0f, -1.0f), Vector3D(2.0f, 1.0f, 1.0f)));
	EXPECT_TRUE(volume.IsBoxInside(Vector3D(-5.0f), Vector3D(5.0f)));
	EXPECT_FALSE(volume.IsBoxInside(Vector3D(-5.0f, 2.0f, -5.0f), Vector3D(5.0f, 3.0f, 5.0f)));

	// corners in any order
	EXPECT_TRUE(volume.IsBoxInside(Vector3D(2.0f, 1.0f, 1.0f), Vector3D(0.9f, -1.0f, -1.0f)));
	EXPECT_FALSE(volume.IsBoxInside(Vector3D(3.0f, 1.0f, 1.0f), Vector3D(2.0f, -1.0f, -1.0f)));

	EXPECT_TRUE(volume.IsTriangleInside(Vector3D(5.0f, 0.0f, 0.0f), Vector3D(-5.0f, 0.0f, 0.0f), Vector3D(0.0f, 5.0f, 0.0f)));
	EXPECT_FALSE(volume.IsTriangleInside(Vector3D(5.0f, 0.0f, 0.0f), Vector3D(6.0f, 0.0f, 0.0f), Vector3D(5.0f, 5.0f, 0.0f)));
}

TEST(MATH_VOLUME_TESTS, BoxEpsilon)
{
	const Volume volume = geomTestUnitVolume();
	const BoundingBox box(Vector3D(1.5f, -1.0f, -1.0f), Vector3D(2.0f, 1.0f, 1.0f));

	// 0.5 outside: inside with a larger epsilon, in every overload
	EXPECT_FALSE(volume.IsBoxInside(box));
	EXPECT_FALSE(volume.IsBoxInside(box, 0.25f));
	EXPECT_TRUE(volume.IsBoxInside(box, 0.75f));
	EXPECT_TRUE(volume.IsBoxInside(box.minPoint, box.maxPoint, 0.75f));
	EXPECT_TRUE(volume.IsBoxInside(box.minPoint.x, box.maxPoint.x, box.minPoint.y, box.maxPoint.y, box.minPoint.z, box.maxPoint.z, 0.75f));
	EXPECT_TRUE(Volume::IsBoxInside(volume.GetPlanes(), box, 0.75f));
	EXPECT_TRUE(Volume::IsBoxInside(volume.GetPlanes(), box.minPoint, box.maxPoint, 0.75f));
}

TEST(MATH_VOLUME_TESTS, FrustumMatchesClipSpace)
{
	// a point is inside when its clip coordinates are within -w..w
	const Matrix4x4 proj(
		1.2f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.6f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0002f, -0.20002f,
		0.0f, 0.0f, 1.0f, 0.0f);

	Volume frustum;
	frustum.LoadAsFrustum(proj, true);

	MathTestInputs in(41);
	int numInside = 0;
	for (int i = 0; i < 2000; ++i)
	{
		const Vector3D p = in.Vec3(20.0f);
		const Vector4D clip = proj * Vector4D(p, 1.0f);
		const float margin = 1e-3f * maAbs(clip.w) + 1e-4f;
		const bool clearlyInside = maAbs(clip.x) < clip.w - margin && maAbs(clip.y) < clip.w - margin && maAbs(clip.z) < clip.w - margin;
		const bool clearlyOutside = maAbs(clip.x) > maAbs(clip.w) + margin || maAbs(clip.y) > maAbs(clip.w) + margin || maAbs(clip.z) > maAbs(clip.w) + margin;
		if (clearlyInside)
		{
			EXPECT_TRUE(frustum.IsPointInside(p)) << i;
			++numInside;
		}
		else if (clearlyOutside)
		{
			EXPECT_FALSE(frustum.IsPointInside(p)) << i;
		}
	}
	EXPECT_GT(numInside, 0);
}

TEST(MATH_BBOX_TESTS, IsValid)
{
	BoundingBox box;
	EXPECT_FALSE(box.IsValid());

	box.AddVertex(Vector3D(1.0f, 2.0f, 3.0f));
	EXPECT_TRUE(box.IsValid());

	// a box inverted on one axis is not valid
	BoundingBox partial;
	partial.minPoint = Vector3D(0.0f, 0.0f, 1.0f);
	partial.maxPoint = Vector3D(1.0f, 1.0f, 0.0f);
	EXPECT_FALSE(partial.IsValid());
}

TEST(MATH_BBOX_TESTS, AddVertices)
{
	MathTestInputs in(51);
	Vector3D points[64];
	for (Vector3D& p : points)
		p = in.Vec3();

	BoundingBox ref;
	for (const Vector3D& p : points)
	{
		ref.minPoint.x = maMin(ref.minPoint.x, p.x);
		ref.minPoint.y = maMin(ref.minPoint.y, p.y);
		ref.minPoint.z = maMin(ref.minPoint.z, p.z);
		ref.maxPoint.x = maMax(ref.maxPoint.x, p.x);
		ref.maxPoint.y = maMax(ref.maxPoint.y, p.y);
		ref.maxPoint.z = maMax(ref.maxPoint.z, p.z);
	}

	BoundingBox box;
	box.AddVertices(points, elementsOf(points));
	EXPECT_EQ(box.minPoint, ref.minPoint);
	EXPECT_EQ(box.maxPoint, ref.maxPoint);

	// adds to the existing box
	BoundingBox half;
	half.AddVertices(points, elementsOf(points) / 2);
	half.AddVertices(points + elementsOf(points) / 2, elementsOf(points) / 2);
	EXPECT_EQ(half.minPoint, ref.minPoint);
	EXPECT_EQ(half.maxPoint, ref.maxPoint);

	BoundingBox strided;
	strided.AddVertices(points, elementsOf(points), 0, sizeof(points[0]));
	EXPECT_EQ(strided.minPoint, ref.minPoint);
	EXPECT_EQ(strided.maxPoint, ref.maxPoint);
}

TEST(MATH_BBOX_TESTS, Intersections)
{
	const BoundingBox box(Vector3D(-1.0f), Vector3D(1.0f));

	EXPECT_TRUE(box.Contains(Vector3D(1.0f, 0.0f, 0.0f)));
	EXPECT_FALSE(box.Contains(Vector3D(1.1f, 0.0f, 0.0f)));
	EXPECT_TRUE(box.Intersects(BoundingBox(Vector3D(1.0f), Vector3D(2.0f))));
	EXPECT_FALSE(box.Intersects(BoundingBox(Vector3D(1.1f), Vector3D(2.0f))));
	EXPECT_TRUE(box.IntersectsSphere(Vector3D(2.0f, 0.0f, 0.0f), 1.0f));
	EXPECT_FALSE(box.IntersectsSphere(Vector3D(2.0f, 2.0f, 0.0f), 1.0f));
	EXPECT_EQ(box.GetCenter(), vec3_zero);

	float tnear = 0.0f;
	float tfar = 0.0f;
	EXPECT_TRUE(box.IntersectsRay(Vector3D(-5.0f, 0.0f, 0.0f), Vector3D(1.0f, 0.0f, 0.0f), tnear, tfar));
	EXPECT_EQ(tnear, 4.0f);
	EXPECT_EQ(tfar, 6.0f);

	// parallel to the planes: zero direction components
	EXPECT_FALSE(box.IntersectsRay(Vector3D(-5.0f, 2.0f, 0.0f), Vector3D(1.0f, 0.0f, 0.0f), tnear, tfar));
	EXPECT_FALSE(box.IntersectsRay(Vector3D(5.0f, 0.0f, 0.0f), Vector3D(1.0f, 0.0f, 0.0f), tnear, tfar));
}
