//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Box/Frustum volume
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "Volume.h"

void maVolume::LoadAsFrustum(const maMat4 &mvp)
{
	m_planes[VOLUME_PLANE_LEFT  ] = maPlane(mvp[12] - mvp[0], mvp[13] - mvp[1], mvp[14] - mvp[2],  mvp[15] - mvp[3]);
	m_planes[VOLUME_PLANE_RIGHT ] = maPlane(mvp[12] + mvp[0], mvp[13] + mvp[1], mvp[14] + mvp[2],  mvp[15] + mvp[3]);

	m_planes[VOLUME_PLANE_TOP   ] = maPlane(mvp[12] - mvp[4], mvp[13] - mvp[5], mvp[14] - mvp[6],  mvp[15] - mvp[7]);
	m_planes[VOLUME_PLANE_BOTTOM] = maPlane(mvp[12] + mvp[4], mvp[13] + mvp[5], mvp[14] + mvp[6],  mvp[15] + mvp[7]);

	m_planes[VOLUME_PLANE_FAR   ] = maPlane(mvp[12] - mvp[8], mvp[13] - mvp[9], mvp[14] - mvp[10], mvp[15] - mvp[11]);
	m_planes[VOLUME_PLANE_NEAR  ] = maPlane(mvp[12] + mvp[8], mvp[13] + mvp[9], mvp[14] + mvp[10], mvp[15] + mvp[11]);
}

void maVolume::LoadAsFrustum(const maMat4 &mvp, bool _PRECISION)
{
	m_planes[VOLUME_PLANE_LEFT] = maPlane(mvp[12] - mvp[0], mvp[13] - mvp[1], mvp[14] - mvp[2], mvp[15] - mvp[3], _PRECISION);
	m_planes[VOLUME_PLANE_RIGHT] = maPlane(mvp[12] + mvp[0], mvp[13] + mvp[1], mvp[14] + mvp[2], mvp[15] + mvp[3], _PRECISION);

	m_planes[VOLUME_PLANE_TOP] = maPlane(mvp[12] - mvp[4], mvp[13] - mvp[5], mvp[14] - mvp[6], mvp[15] - mvp[7], _PRECISION);
	m_planes[VOLUME_PLANE_BOTTOM] = maPlane(mvp[12] + mvp[4], mvp[13] + mvp[5], mvp[14] + mvp[6], mvp[15] + mvp[7], _PRECISION);

	m_planes[VOLUME_PLANE_FAR] = maPlane(mvp[12] - mvp[8], mvp[13] - mvp[9], mvp[14] - mvp[10], mvp[15] - mvp[11], _PRECISION);
	m_planes[VOLUME_PLANE_NEAR] = maPlane(mvp[12] + mvp[8], mvp[13] + mvp[9], mvp[14] + mvp[10], mvp[15] + mvp[11], _PRECISION);
}

void maVolume::LoadBoundingBox(const maVec3 &mins, const maVec3 &maxs)
{
	m_planes[VOLUME_PLANE_LEFT  ] = maPlane(1.0f, 0.0f, 0.0f,  -mins.x);
	m_planes[VOLUME_PLANE_RIGHT ] = maPlane(-1.0f, 0.0f, 0.0f,  maxs.x);

	m_planes[VOLUME_PLANE_TOP   ] = maPlane(0.0f, -1.0f, 0.0f, maxs.y);
	m_planes[VOLUME_PLANE_BOTTOM] = maPlane(0.0f, 1.0f, 0.0f, -mins.y);

	m_planes[VOLUME_PLANE_FAR   ] = maPlane(0.0f, 0.0f, -1.0f, maxs.z);
	m_planes[VOLUME_PLANE_NEAR  ] = maPlane(0.0f, 0.0f, 1.0f, -mins.z);
}

void maVolume::LoadBoundingBox(const maVec3 &mins, const maVec3 &maxs, bool _PRECISION)
{
	m_planes[VOLUME_PLANE_LEFT] = maPlane(1.0f, 0.0f, 0.0f, -mins.x, _PRECISION);
	m_planes[VOLUME_PLANE_RIGHT] = maPlane(-1.0f, 0.0f, 0.0f, maxs.x, _PRECISION);

	m_planes[VOLUME_PLANE_TOP] = maPlane(0.0f, -1.0f, 0.0f, maxs.y, _PRECISION);
	m_planes[VOLUME_PLANE_BOTTOM] = maPlane(0.0f, 1.0f, 0.0f, -mins.y, _PRECISION);

	m_planes[VOLUME_PLANE_FAR] = maPlane(0.0f, 0.0f, -1.0f, maxs.z, _PRECISION);
	m_planes[VOLUME_PLANE_NEAR] = maPlane(0.0f, 0.0f, 1.0f, -mins.z, _PRECISION);
}

// returns back bounding box if not frustum.
void maVolume::GetBBOXBack(maVec3 &mins, maVec3 &maxs) const
{
	mins = maVec3(-m_planes[VOLUME_PLANE_LEFT].offset, -m_planes[VOLUME_PLANE_BOTTOM].offset, -m_planes[VOLUME_PLANE_NEAR].offset);
	maxs = maVec3(m_planes[VOLUME_PLANE_RIGHT].offset, m_planes[VOLUME_PLANE_TOP].offset, m_planes[VOLUME_PLANE_FAR].offset);
}

void maVolume::SetupPlane(const maPlane &pl, int n)
{
	m_planes[n] = pl;
}

bool maVolume::IsPointInside(const maVec3 &pos) const
{
	return IsPointInside(GetPlanes(), pos);
}

bool maVolume::IsSphereInside(const maVec3 &pos, const float radius) const
{
    return IsSphereInside(GetPlanes(), pos, radius);
}

bool maVolume::IsTriangleInside(const maVec3& v0, const maVec3& v1, const maVec3& v2) const
{
	return IsTriangleInside(GetPlanes(), v0, v1, v2);
}

bool maVolume::IsBoxFullyInside(const maBox& box) const
{
	for (const maPlane& pl : m_planes)
	{
		const maVec3 nearCorner(
			pl.normal.x > 0.0f ? box.minPoint.x : box.maxPoint.x,
			pl.normal.y > 0.0f ? box.minPoint.y : box.maxPoint.y,
			pl.normal.z > 0.0f ? box.minPoint.z : box.maxPoint.z);
		if (pl.Distance(nearCorner) <= 0.0f)
			return false;
	}
	return true;
}

bool maVolume::IsTriangleTouching(const maVec3& v0, const maVec3& v1, const maVec3& v2) const
{
	if (!IsTriangleInside(v0, v1, v2))
		return false;

	if (IsPointInside(v0) || IsPointInside(v1) || IsPointInside(v2))
		return true;

	// cut the triangle by the planes, each adds one vertex at most
	maVec3 polys[2][3 + VOLUME_PLANE_COUNT] = { { v0, v1, v2 } };
	int numVerts = 3;
	int current = 0;
	for (const maPlane& pl : m_planes)
	{
		const maVec3* src = polys[current];
		maVec3* dst = polys[current ^ 1];
		int numClipped = 0;

		maVec3 prev = src[numVerts - 1];
		float prevDist = pl.Distance(prev);
		for (int i = 0; i < numVerts; ++i)
		{
			const maVec3 vert = src[i];
			const float dist = pl.Distance(vert);
			if ((prevDist > 0.0f) != (dist > 0.0f))
				dst[numClipped++] = maLerp(prev, vert, prevDist / (prevDist - dist));
			if (dist > 0.0f)
				dst[numClipped++] = vert;
			prev = vert;
			prevDist = dist;
		}

		if (numClipped < 3)
			return false;

		numVerts = numClipped;
		current ^= 1;
	}
	return true;
}

bool maVolume::IsBoxInside(const maBox& box, const float eps) const
{
	return IsBoxInside(GetPlanes(), box.minPoint, box.maxPoint, eps);
}

bool maVolume::IsBoxInside(const maVec3 &mins, const maVec3 &maxs, const float eps) const
{
	return IsBoxInside(GetPlanes(), mins.x, maxs.x, mins.y, maxs.y, mins.z, maxs.z, eps);
}

bool maVolume::IsBoxInside(const float minX, const float maxX, const float minY, const float maxY, const float minZ, const float maxZ, const float eps) const
{
	return IsBoxInside(GetPlanes(), minX, maxX, minY, maxY, minZ, maxZ, eps);
}

bool maVolume::IsIntersectsRay(const maVec3 &start,const maVec3 &dir, maVec3& intersectionPos, float eps, int* planeId) const
{
	return IsIntersectsRay(GetPlanes(), start, dir, intersectionPos, eps, planeId);
}

maVec3 maVolume::GetFarLeftUp() const
{
	maVec3 p;
	m_planes[VOLUME_PLANE_FAR].GetIntersectionWithPlanes(
		m_planes[VOLUME_PLANE_TOP],
		m_planes[VOLUME_PLANE_LEFT], p);

	return p;
}

maVec3 maVolume::GetFarLeftDown() const
{
	maVec3 p;
	m_planes[VOLUME_PLANE_FAR].GetIntersectionWithPlanes(
		m_planes[VOLUME_PLANE_BOTTOM],
		m_planes[VOLUME_PLANE_LEFT], p);

	return p;
}

maVec3 maVolume::GetFarRightUp() const
{
	maVec3 p;
	m_planes[VOLUME_PLANE_FAR].GetIntersectionWithPlanes(
		m_planes[VOLUME_PLANE_TOP],
		m_planes[VOLUME_PLANE_RIGHT], p);

	return p;
}

maVec3 maVolume::GetFarRightDown() const
{
	maVec3 p;
	m_planes[VOLUME_PLANE_FAR].GetIntersectionWithPlanes(
		m_planes[VOLUME_PLANE_BOTTOM],
		m_planes[VOLUME_PLANE_RIGHT], p);

	return p;
}

bool maVolume::IsPointInside(ArrayCRef<maPlane> planes, const maVec3& pos)
{
	// pointer access: operator[] of ArrayCRef checks the index with an assert on every plane
	for (const maPlane* pl = planes.ptr(), *plEnd = pl + planes.numElem(); pl != plEnd; ++pl)
	{
		if (pl->Distance(pos) <= 0)
			return false;
	}
	return true;
}

bool maVolume::IsSphereInside(ArrayCRef<maPlane> planes, const maVec3& pos, const float radius)
{
	for (const maPlane* pl = planes.ptr(), *plEnd = pl + planes.numElem(); pl != plEnd; ++pl)
	{
		if (pl->Distance(pos) <= -radius)
			return false;
	}
	return true;
}

bool maVolume::IsTriangleInside(ArrayCRef<maPlane> planes, const maVec3& v0, const maVec3& v1, const maVec3& v2)
{
	for (const maPlane* pl = planes.ptr(), *plEnd = pl + planes.numElem(); pl != plEnd; ++pl)
	{
		if (pl->Distance(v0) > 0) continue;
		if (pl->Distance(v1) > 0) continue;
		if (pl->Distance(v2) > 0) continue;
		return false;
	}

	return true;
}


bool maVolume::IsBoxInside(ArrayCRef<maPlane> planes, const float minX, const float maxX, const float minY, const float maxY, const float minZ, const float maxZ, const float eps)
{
	for (const maPlane* pl = planes.ptr(), *plEnd = pl + planes.numElem(); pl != plEnd; ++pl)
	{
		// the box is outside the plane when its farthest corner along the normal is:
		// the larger product of each axis gives the largest of the 8 corner distances,
		// bit for bit, with the min and max corners in any order
		const maVec3& n = pl->normal;
		const float farDist = maMax(n.x * minX, n.x * maxX) + maMax(n.y * minY, n.y * maxY) + maMax(n.z * minZ, n.z * maxZ) + pl->offset;
		if (farDist > -eps)
			continue;

		return false;
	}
	return true;
}

bool maVolume::IsBoxInside(ArrayCRef<maPlane> planes, const maVec3& mins, const maVec3& maxs, const float eps)
{
	return IsBoxInside(planes, mins.x, maxs.x, mins.y, maxs.y, mins.z, maxs.z, eps);
}

bool maVolume::IsBoxInside(ArrayCRef<maPlane> planes, const maBox& box, const float eps)
{
	return IsBoxInside(planes, box.minPoint, box.maxPoint, eps);
}

bool maVolume::IsIntersectsRay(ArrayCRef<maPlane> planes, const maVec3& start, const maVec3& dir, maVec3& intersectionPos, float eps, int* _planeId)
{
	maVec3 isectPos;
	float bestDist = F_INFINITY;
	int planeId = -1;

	for (int i = 0; i < planes.numElem(); i++)
	{
		if (!planes[i].GetIntersectionWithRay(start, dir, isectPos))
			continue;

		const maVec3 v = start - isectPos;
		const float dist = maLengthSqr(start - isectPos);

		// check sphere because we have epsilon
		if (dist < bestDist && IsSphereInside(planes, isectPos + dir * eps, eps))
		{
			intersectionPos = isectPos;
			bestDist = dist;
			planeId = i;
		}
	}

	if (_planeId)
		*_planeId = planeId;

	return bestDist < F_INFINITY * 0.999f;
}

