//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Plane, bounding box and volume tests, boundaries included
//////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#include "core/core_common.h"
#include "math/Utility.h"
#include "math_test_utils.h"

// the box from -1 to 1 as a volume: planes face inwards
static maVolume geomTestUnitVolume()
{
	maVolume volume;
	volume.SetupPlane(maPlane(1.0f, 0.0f, 0.0f, 1.0f, true), 0);
	volume.SetupPlane(maPlane(-1.0f, 0.0f, 0.0f, 1.0f, true), 1);
	volume.SetupPlane(maPlane(0.0f, 1.0f, 0.0f, 1.0f, true), 2);
	volume.SetupPlane(maPlane(0.0f, -1.0f, 0.0f, 1.0f, true), 3);
	volume.SetupPlane(maPlane(0.0f, 0.0f, 1.0f, 1.0f, true), 4);
	volume.SetupPlane(maPlane(0.0f, 0.0f, -1.0f, 1.0f, true), 5);
	return volume;
}

TEST(MATH_PLANE_TESTS, DistanceClassify)
{
	const maPlane pl(maVec3(0.0f, 2.0f, 0.0f), -2.0f, true);
	EXPECT_EQ(pl.normal, maVec3(0.0f, 1.0f, 0.0f));
	EXPECT_EQ(pl.offset, -1.0f);
	EXPECT_EQ(pl.Distance(maVec3(5.0f, 3.0f, -2.0f)), 2.0f);
	EXPECT_EQ(pl.ClassifyPoint(maVec3(0.0f, 2.0f, 0.0f)), CP_FRONT);
	EXPECT_EQ(pl.ClassifyPoint(maVec3(0.0f, 0.0f, 0.0f)), CP_BACK);
	EXPECT_EQ(pl.ClassifyPoint(maVec3(0.0f, 1.0f, 0.0f)), CP_ONPLANE);

	// counter-clockwise points seen from the front
	const maPlane tri(maVec3(0.0f, 0.0f, 0.0f), maVec3(1.0f, 0.0f, 0.0f), maVec3(0.0f, 0.0f, 1.0f), true);
	EXPECT_NEAR(maAbs(tri.normal.y), 1.0f, 1e-6f);
	EXPECT_EQ(tri.Distance(vec3_zero), 0.0f);
}

TEST(MATH_VOLUME_TESTS, Boundaries)
{
	const maVolume volume = geomTestUnitVolume();

	EXPECT_TRUE(volume.IsPointInside(vec3_zero));
	// a point on a plane is outside
	EXPECT_FALSE(volume.IsPointInside(maVec3(1.0f, 0.0f, 0.0f)));
	EXPECT_FALSE(volume.IsPointInside(maVec3(0.0f, 0.0f, 2.0f)));

	// a sphere touching a plane from outside is outside
	EXPECT_TRUE(volume.IsSphereInside(maVec3(1.5f, 0.0f, 0.0f), 0.75f));
	EXPECT_FALSE(volume.IsSphereInside(maVec3(1.5f, 0.0f, 0.0f), 0.5f));
	EXPECT_FALSE(volume.IsSphereInside(maVec3(1.5f, 0.0f, 0.0f), 0.25f));

	// a box touching a plane from outside is outside, a crossing box is inside
	EXPECT_FALSE(volume.IsBoxInside(maVec3(1.0f, -1.0f, -1.0f), maVec3(2.0f, 1.0f, 1.0f)));
	EXPECT_TRUE(volume.IsBoxInside(maVec3(0.9f, -1.0f, -1.0f), maVec3(2.0f, 1.0f, 1.0f)));
	EXPECT_TRUE(volume.IsBoxInside(maVec3(-5.0f), maVec3(5.0f)));
	EXPECT_FALSE(volume.IsBoxInside(maVec3(-5.0f, 2.0f, -5.0f), maVec3(5.0f, 3.0f, 5.0f)));

	// corners in any order
	EXPECT_TRUE(volume.IsBoxInside(maVec3(2.0f, 1.0f, 1.0f), maVec3(0.9f, -1.0f, -1.0f)));
	EXPECT_FALSE(volume.IsBoxInside(maVec3(3.0f, 1.0f, 1.0f), maVec3(2.0f, -1.0f, -1.0f)));

	EXPECT_TRUE(volume.IsTriangleInside(maVec3(5.0f, 0.0f, 0.0f), maVec3(-5.0f, 0.0f, 0.0f), maVec3(0.0f, 5.0f, 0.0f)));
	EXPECT_FALSE(volume.IsTriangleInside(maVec3(5.0f, 0.0f, 0.0f), maVec3(6.0f, 0.0f, 0.0f), maVec3(5.0f, 5.0f, 0.0f)));
}

TEST(MATH_VOLUME_TESTS, FullyInsideAndTouching)
{
	const maVolume volume = geomTestUnitVolume();

	EXPECT_TRUE(volume.IsBoxFullyInside(maBox(maVec3(-0.5f), maVec3(0.9f))));
	EXPECT_FALSE(volume.IsBoxFullyInside(maBox(maVec3(-0.5f), maVec3(1.0f))));
	EXPECT_FALSE(volume.IsBoxFullyInside(maBox(maVec3(-2.0f), maVec3(2.0f))));

	// a vertex inside, a crossing without vertices inside, around the volume
	EXPECT_TRUE(volume.IsTriangleTouching(vec3_zero, maVec3(5.0f, 0.0f, 0.0f), maVec3(5.0f, 5.0f, 0.0f)));
	EXPECT_TRUE(volume.IsTriangleTouching(maVec3(5.0f, 0.0f, 0.0f), maVec3(-5.0f, 0.0f, 0.0f), maVec3(0.0f, 5.0f, 0.0f)));
	EXPECT_TRUE(volume.IsTriangleTouching(maVec3(-9.0f, -9.0f, 0.0f), maVec3(9.0f, -9.0f, 0.0f), maVec3(0.0f, 9.0f, 0.0f)));

	// passes by the corner
	const maVec3 cornerTri[] = { maVec3(2.5f, 0.0f, 0.0f), maVec3(0.0f, 2.5f, 0.0f), maVec3(2.5f, 2.5f, 0.0f) };
	EXPECT_TRUE(volume.IsTriangleInside(cornerTri[0], cornerTri[1], cornerTri[2]));
	EXPECT_FALSE(volume.IsTriangleTouching(cornerTri[0], cornerTri[1], cornerTri[2]));
}

TEST(MATH_UTILITY_TESTS, PointSegment)
{
	const maVec2 start(1.0f, 1.0f);
	const maVec2 end(5.0f, 1.0f);
	EXPECT_EQ(maLineSegProjection(start, end, maVec2(2.0f, 7.0f)), 0.25f);
	EXPECT_EQ(maLineSegProjection(start, end, maVec2(-3.0f, 1.0f)), 0.0f);
	EXPECT_EQ(maLineSegProjection(start, end, maVec2(9.0f, 1.0f)), 1.0f);
	EXPECT_EQ(maLineSegProjection(start, start, end), 0.0f);
	EXPECT_EQ(maLineSegProjection(vec3_zero, maVec3(0.0f, 0.0f, 4.0f), maVec3(3.0f, 3.0f, 1.0f)), 0.25f);

	EXPECT_EQ(maDistancePointSeg2D(maVec2(2.0f, 4.0f), start, end), 3.0f);
	EXPECT_EQ(maDistancePointSeg2D(maVec2(8.0f, 5.0f), start, end), 5.0f);
	EXPECT_EQ(maDistancePointSeg2D(end, start, start), 4.0f);
}

TEST(MATH_VOLUME_TESTS, BoxEpsilon)
{
	const maVolume volume = geomTestUnitVolume();
	const maBox box(maVec3(1.5f, -1.0f, -1.0f), maVec3(2.0f, 1.0f, 1.0f));

	// 0.5 outside: inside with a larger epsilon, in every overload
	EXPECT_FALSE(volume.IsBoxInside(box));
	EXPECT_FALSE(volume.IsBoxInside(box, 0.25f));
	EXPECT_TRUE(volume.IsBoxInside(box, 0.75f));
	EXPECT_TRUE(volume.IsBoxInside(box.minPoint, box.maxPoint, 0.75f));
	EXPECT_TRUE(volume.IsBoxInside(box.minPoint.x, box.maxPoint.x, box.minPoint.y, box.maxPoint.y, box.minPoint.z, box.maxPoint.z, 0.75f));
	EXPECT_TRUE(maVolume::IsBoxInside(volume.GetPlanes(), box, 0.75f));
	EXPECT_TRUE(maVolume::IsBoxInside(volume.GetPlanes(), box.minPoint, box.maxPoint, 0.75f));
}

TEST(MATH_VOLUME_TESTS, FrustumMatchesClipSpace)
{
	// a point is inside when its clip coordinates are within -w..w
	const maMat4 proj(
		1.2f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.6f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0002f, -0.20002f,
		0.0f, 0.0f, 1.0f, 0.0f);

	maVolume frustum;
	frustum.LoadAsFrustum(proj, true);

	MathTestInputs in(41);
	int numInside = 0;
	for (int i = 0; i < 2000; ++i)
	{
		const maVec3 p = in.Vec3(20.0f);
		const maVec4 clip = proj * maVec4(p, 1.0f);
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
	maBox box;
	EXPECT_FALSE(box.IsValid());

	box.AddVertex(maVec3(1.0f, 2.0f, 3.0f));
	EXPECT_TRUE(box.IsValid());

	// a box inverted on one axis is not valid
	maBox partial;
	partial.minPoint = maVec3(0.0f, 0.0f, 1.0f);
	partial.maxPoint = maVec3(1.0f, 1.0f, 0.0f);
	EXPECT_FALSE(partial.IsValid());
}

TEST(MATH_BBOX_TESTS, AddVertices)
{
	MathTestInputs in(51);
	maVec3 points[64];
	for (maVec3& p : points)
		p = in.Vec3();

	maBox ref;
	for (const maVec3& p : points)
	{
		ref.minPoint.x = maMin(ref.minPoint.x, p.x);
		ref.minPoint.y = maMin(ref.minPoint.y, p.y);
		ref.minPoint.z = maMin(ref.minPoint.z, p.z);
		ref.maxPoint.x = maMax(ref.maxPoint.x, p.x);
		ref.maxPoint.y = maMax(ref.maxPoint.y, p.y);
		ref.maxPoint.z = maMax(ref.maxPoint.z, p.z);
	}

	maBox box;
	box.AddVertices(points, elementsOf(points));
	EXPECT_EQ(box.minPoint, ref.minPoint);
	EXPECT_EQ(box.maxPoint, ref.maxPoint);

	// adds to the existing box
	maBox half;
	half.AddVertices(points, elementsOf(points) / 2);
	half.AddVertices(points + elementsOf(points) / 2, elementsOf(points) / 2);
	EXPECT_EQ(half.minPoint, ref.minPoint);
	EXPECT_EQ(half.maxPoint, ref.maxPoint);

	maBox strided;
	strided.AddVertices(points, elementsOf(points), 0, sizeof(points[0]));
	EXPECT_EQ(strided.minPoint, ref.minPoint);
	EXPECT_EQ(strided.maxPoint, ref.maxPoint);
}

TEST(MATH_BBOX_TESTS, Intersections)
{
	const maBox box(maVec3(-1.0f), maVec3(1.0f));

	EXPECT_TRUE(box.Contains(maVec3(1.0f, 0.0f, 0.0f)));
	EXPECT_FALSE(box.Contains(maVec3(1.1f, 0.0f, 0.0f)));
	EXPECT_TRUE(box.Intersects(maBox(maVec3(1.0f), maVec3(2.0f))));
	EXPECT_FALSE(box.Intersects(maBox(maVec3(1.1f), maVec3(2.0f))));
	EXPECT_TRUE(box.IntersectsSphere(maVec3(2.0f, 0.0f, 0.0f), 1.0f));
	EXPECT_FALSE(box.IntersectsSphere(maVec3(2.0f, 2.0f, 0.0f), 1.0f));
	EXPECT_EQ(box.GetCenter(), vec3_zero);

	float tnear = 0.0f;
	float tfar = 0.0f;
	EXPECT_TRUE(box.IntersectsRay(maVec3(-5.0f, 0.0f, 0.0f), maVec3(1.0f, 0.0f, 0.0f), tnear, tfar));
	EXPECT_EQ(tnear, 4.0f);
	EXPECT_EQ(tfar, 6.0f);

	// parallel to the planes: zero direction components
	EXPECT_FALSE(box.IntersectsRay(maVec3(-5.0f, 2.0f, 0.0f), maVec3(1.0f, 0.0f, 0.0f), tnear, tfar));
	EXPECT_FALSE(box.IntersectsRay(maVec3(5.0f, 0.0f, 0.0f), maVec3(1.0f, 0.0f, 0.0f), tnear, tfar));
}
