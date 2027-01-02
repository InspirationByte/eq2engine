//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Box
//				Frustum volume
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "ds/ArrayRef.h"

enum EVolumePlane
{
	VOLUME_PLANE_LEFT	   = 0,
	VOLUME_PLANE_RIGHT,  //= 1,
	VOLUME_PLANE_TOP,    //= 2,
	VOLUME_PLANE_BOTTOM, //= 3,
	VOLUME_PLANE_FAR,    //= 4,
	VOLUME_PLANE_NEAR,   //= 5
};


class maVolume
{
public:
	static constexpr const int VOLUME_PLANE_COUNT = 6;

	void				LoadAsFrustum(const maMat4 &mvp);

	// precision constructor
	void				LoadAsFrustum(const maMat4 &mvp, bool _PRECISION);

	void				LoadBoundingBox(const maVec3 &mins, const maVec3 &maxs);

	// precision constructor
	void				LoadBoundingBox(const maVec3 &mins, const maVec3 &maxs, bool _PRECISION);

	// returns back bounding box if not frustum.
	void				GetBBOXBack(maVec3 &mins, maVec3 &maxs) const;

	bool				IsPointInside(const maVec3 &pos) const;
	bool				IsSphereInside(const maVec3& pos, const float radius) const;
	bool				IsBoxInside(const float minX, const float maxX, const float minY, const float maxY, const float minZ, const float maxZ, const float eps = 0.0f) const;
	bool				IsBoxInside(const maVec3 &mins, const maVec3 &maxs, const float eps = 0.0f) const;
	bool				IsBoxInside(const maBox& box, const float eps = 0.0f) const;
	bool				IsTriangleInside(const maVec3& v0, const maVec3& v1, const maVec3& v2) const;

	// IsBoxInside is true for any overlap, IsTriangleInside also for triangles near the volume corners. These are exact:
	bool				IsBoxFullyInside(const maBox& box) const;	// every corner of the box
	bool				IsTriangleTouching(const maVec3& v0, const maVec3& v1, const maVec3& v2) const;	// any part of the triangle

	bool				IsIntersectsRay(const maVec3 &start,const maVec3 &dir, maVec3 &intersectionPos, float eps = 0.0f, int* planeId = nullptr) const;

	const maPlane&		GetPlane(const int plane) const { return m_planes[plane]; }
	ArrayCRef<maPlane>	GetPlanes() const { return m_planes; }

	void				SetupPlane(const maPlane &pl, int n);

	maVec3			GetFarRightDown() const;
	maVec3			GetFarRightUp() const;
	maVec3			GetFarLeftDown() const;
	maVec3			GetFarLeftUp() const;

	static bool			IsPointInside(ArrayCRef<maPlane> planes, const maVec3& pos);
	static bool			IsSphereInside(ArrayCRef<maPlane> planes, const maVec3& pos, const float radius);
	static bool			IsBoxInside(ArrayCRef<maPlane> planes, const float minX, const float maxX, const float minY, const float maxY, const float minZ, const float maxZ, const float eps = 0.0f);
	static bool			IsBoxInside(ArrayCRef<maPlane> planes, const maVec3& mins, const maVec3& maxs, const float eps = 0.0f);
	static bool			IsBoxInside(ArrayCRef<maPlane> planes, const maBox& box, const float eps = 0.0f);
	static bool			IsTriangleInside(ArrayCRef<maPlane> planes, const maVec3& v0, const maVec3& v1, const maVec3& v2);
	static bool			IsIntersectsRay(ArrayCRef<maPlane> planes, const maVec3& start, const maVec3& dir, maVec3& intersectionPos, float eps = 0.0f, int* planeId = nullptr);

protected:
	maPlane			m_planes[VOLUME_PLANE_COUNT];
};

inline maVolume operator * (const maMat4 &m, const maVolume &v)
{
	maVolume out;
	for(int i = 0; i < 6; i++)
	{
		maPlane pl = m * v.GetPlane(i);
		out.SetupPlane(pl, i);
	}
	return out;
}