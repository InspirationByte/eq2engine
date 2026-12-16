//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Math additional utilites
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "Utility.h"

int maHashVector2D(const Vector2D& v, float tolerance)
{
	const IVector2D fixed = v / tolerance;
	return (fixed.x * 12391) + (fixed.y * 14561);
}

int maHashVector3D(const Vector3D& v, float tolerance)
{
	const IVector3D fixed = v / tolerance;
	return (fixed.x * 12391) + (fixed.y * 14561) + (fixed.z * 18397);
}

float maSnapFloat(float gridSpacing, float val)
{
	return maRound(static_cast<double>(val / gridSpacing)) * gridSpacing;
}

Vector3D maSnapVector(float gridSpacing, const Vector3D& vector)
{
	return Vector3D(
		maSnapFloat(gridSpacing, vector.x),
		maSnapFloat(gridSpacing, vector.y),
		maSnapFloat(gridSpacing, vector.z));
}

bool maPointToScreen(const Vector3D& point, Vector3D& screen, const Matrix4x4& worldToScreen, const Vector2D& screenDims)
{
	const Vector4D outMat = worldToScreen * Vector4D(point, 1.0f);

	const bool behind = (outMat.w < 0);
	const float zDiv = outMat.w == 0.0f ? 1.0f : (1.0f / outMat.w);

	screen.x = (screenDims.x + screenDims.x * outMat.x * zDiv) * 0.5f;
	screen.y = (screenDims.y - screenDims.y * outMat.y * zDiv) * 0.5f;
	screen.z = outMat.z * outMat.w * 2.0f;

	return behind;
}

bool maPointToScreen(const Vector3D& point, Vector2D& screen, const Matrix4x4& worldToScreen, const Vector2D& screenDims)
{
	Vector3D tmpScreen;
	const bool behind = maPointToScreen(point, tmpScreen, worldToScreen, screenDims);
	screen = tmpScreen.xy();
	return behind;
}

void maScreenToDirection( const Vector2D& pointOnScreen, const Vector2D& screenSize,
						const Vector3D& cameraPosition, const Matrix4x4& proj, const Matrix4x4& view, bool isOrthogonal,
						Vector3D& start, Vector3D& dir)
{
	Volume frustum;
	frustum.LoadAsFrustum(proj * (view * maTranslate(cameraPosition)));

	const Vector3D farLeftUp = frustum.GetFarLeftUp();
	const Vector3D leftToRightVec = frustum.GetFarRightUp() - farLeftUp;
	const Vector3D upToDownVec = frustum.GetFarLeftDown() - farLeftUp;

	const float dx = pointOnScreen.x / screenSize.x;
	const float dy = pointOnScreen.y / screenSize.y;

	if (isOrthogonal)
		start = cameraPosition + (leftToRightVec * (dx - 0.5f)) + (upToDownVec * (dy - 0.5f));
	else
		start = cameraPosition;

	dir = farLeftUp + leftToRightVec * dx + upToDownVec * dy;
}

void maScreenFrustum(const AARectangle& rect, const Vector2D& screenSize,
	const Matrix4x4& proj, const Matrix4x4& view, 
	Volume& newFrustum)
{
	Volume frustum;
	frustum.LoadAsFrustum(proj * (view));

	const Vector3D farLeftUp = frustum.GetFarLeftUp();

	const Vector3D leftToRightVec = frustum.GetFarRightUp() - farLeftUp;
	const Vector3D upToDownVec = frustum.GetFarLeftDown() - farLeftUp;

	// WTF
	const float dl = 1.0f - rect.rightBottom.x / screenSize.x;
	const float dr = 1.0f - rect.leftTop.x / screenSize.x;
	const float dt = rect.leftTop.y / screenSize.y;
	const float db = rect.rightBottom.y / screenSize.y;

	const Vector3D nl = maNormalize(maLerp(frustum.GetPlane(VOLUME_PLANE_LEFT).normal, -frustum.GetPlane(VOLUME_PLANE_RIGHT).normal, dl));
	const Vector3D nr = maNormalize(maLerp(-frustum.GetPlane(VOLUME_PLANE_LEFT).normal, frustum.GetPlane(VOLUME_PLANE_RIGHT).normal, dr));
	const Vector3D nt = maNormalize(maLerp(frustum.GetPlane(VOLUME_PLANE_TOP).normal, -frustum.GetPlane(VOLUME_PLANE_BOTTOM).normal, dt));
	const Vector3D nb = maNormalize(maLerp(-frustum.GetPlane(VOLUME_PLANE_TOP).normal, frustum.GetPlane(VOLUME_PLANE_BOTTOM).normal, db));

	newFrustum = frustum;
	newFrustum.SetupPlane(Plane(nl, -maDot(nl, farLeftUp + leftToRightVec * dl)), VOLUME_PLANE_LEFT);
	newFrustum.SetupPlane(Plane(nr, -maDot(nr, farLeftUp + leftToRightVec * dr)), VOLUME_PLANE_RIGHT);
	newFrustum.SetupPlane(Plane(nt, -maDot(nt, farLeftUp + upToDownVec * dt)), VOLUME_PLANE_TOP);
	newFrustum.SetupPlane(Plane(nb, -maDot(nb, farLeftUp + upToDownVec * db)), VOLUME_PLANE_BOTTOM);
}

Vector2D maUVFromPointOnTriangle(const Vector3D& p1, const Vector3D& p2, const Vector3D& p3,
	const Vector2D& uv1, const Vector2D& uv2, const Vector2D& uv3,
	const Vector3D& point)
{
	// edges
	const Vector3D v0 = p3 - p1;
	const Vector3D v1 = p2 - p1;
	const Vector3D v2 = point - p1;

	// edge lengths
	const float dot00 = maDot(v0, v0);
	const float dot01 = maDot(v0, v1);
	const float dot02 = maDot(v0, v2);
	const float dot11 = maDot(v1, v1);
	const float dot12 = maDot(v1, v2);

	// make barycentric coordinates
	const float invDenom = 1.0f / (dot00 * dot11 - dot01 * dot01);

	const float u = (dot11 * dot02 - dot01 * dot12) * invDenom;
	const float v = (dot00 * dot12 - dot01 * dot02) * invDenom;

	const Vector2D t2 = uv2 - uv1;
	const Vector2D t1 = uv3 - uv1;

	return uv1 + t1 * u + t2 * v;
}

Vector3D maPointFromUVOnTriangle(const Vector3D& v1, const Vector3D& v2, const Vector3D& v3,
	const Vector3D& t1, const Vector3D& t2, const Vector3D& t3,
	const Vector2D& p)
{
	const float i = 1.0f / ((t2.x - t1.x) * (t3.y - t1.y) - (t2.y - t1.y) * (t3.x - t1.x));
	const float s = i * ((t3.y - t1.y) * (p.x - t1.x) - (t3.x - t1.x) * (p.y - t1.y));
	const float t = i * (-(t2.y - t1.y) * (p.x - t1.x) + (t2.x - t1.x) * (p.y - t1.y));

	return Vector3D(v1 + s * (v2 - v1) + t * (v3 - v1));
}

bool maIsPointInCone(const Vector3D& pt, const Vector3D& origin, const Vector3D& axis, float cosAngle, float coneLength)
{
	const Vector3D delta = pt - origin;

	const float dist = maLength(delta);
	const float fdot = maDot(maNormalize(delta), axis);

	if (fdot < cosAngle)
		return false;

	if (dist * fdot > coneLength)
		return false;

	return true;
}

// checks rat for triangle intersection
bool maIsRayIntersectsTriangle(const Vector3D& pt1, const Vector3D& pt2, const Vector3D& pt3, const Vector3D& linept, const Vector3D& vect, float& fraction, bool doTwoSided)
{
	// get triangle edges
	const Vector3D edge1 = pt2 - pt1;
	const Vector3D edge2 = pt3 - pt1;

	// find normal
	const Vector3D pvec = maCross(vect, edge2);
	const Vector3D tvec = linept - pt1;
	const Vector3D qvec = maCross(tvec, edge1);

	const float det = maDot(edge1, pvec);
	if (!doTwoSided)
	{
		// Use culling
		if (det < F_EPS)
			return false;

		Vector2D uvCoord;
		uvCoord.x = maDot(tvec, pvec);

		if (uvCoord.x < 0.0f || uvCoord.x > det)
			return false;

		uvCoord.y = maDot(vect, qvec);

		if (uvCoord.y < 0.0f || uvCoord.y + uvCoord.x > det)
			return false;

		const float invDet = 1.0f / det;

		fraction = maDot(edge2, qvec) * invDet;
	}
	else
	{
		// No culling
		if (det > -F_EPS && det < F_EPS)
			return false;

		const float invDet = 1.0f / det;

		Vector2D uvCoord;
		uvCoord.x = maDot(tvec, pvec) * invDet;

		if (uvCoord.x < 0.0f || uvCoord.x > 1.0f)
			return false;

		Vector3D qvec = maCross(tvec, edge1);
		uvCoord.y = maDot(vect, qvec) * invDet;

		if (uvCoord.y < 0.0f || uvCoord.y + uvCoord.x > 1.0f)
			return false;

		fraction = maDot(edge2, qvec) * invDet;
	}

	return true;
}

bool maPlaneTriangleIntersection(const Plane& plane, const Vector3D verts[3], FixedArray<Vector3D, 2>& isectPoints)
{
	float dist[3];
	for (int i = 0; i < 3; ++i)
		dist[i] = plane.Distance(verts[i]);

	for (int i = 0; i < 3; ++i) 
	{
		const int j = (i + 1) % 3;
		const float d0 = dist[i];
		const float d1 = dist[j];

		// Skip if points are on the same side of the plane (no intersection)
		if (d0 * d1 > 0)
			continue;

		const float denom = d0 - d1;
		if (maAbs(denom) < F_EPS)
			continue;

		const float t = d0 / denom;
		const Vector3D p0 = verts[i];
		const Vector3D p1 = verts[j];
		const Vector3D isectPoint = p0 + t * (p1 - p0);
		isectPoints.append(isectPoint);

		if (isectPoints.isFull())
			return true;
	}

	return false;
}

bool maLineIntersectsLine2D(const Vector2D& v1, const Vector2D& v2, const Vector2D& lB, const Vector2D& lE, Vector2D& isectPoint)
{
	const float a = v2.x - v1.x;
	const float b = v2.y - v1.y;
	const float A = lE.x - lB.x;
	const float B = lE.y - lB.y;

	const float d = A * b - B * a;
	if (d < F_EPS && d > -F_EPS)
		return false;

	const float s = ((lB.y - v1.y) * a - (lB.x - v1.x) * b) / d;
	isectPoint.x = lB.x + s * A;
	isectPoint.y = lB.y + s * B;
	return true;
}

bool maLineSegIntersectsLineSeg2D(const Vector2D& lAB, const Vector2D& lAE, const Vector2D& lBB, const Vector2D& lBE, Vector2D& isectPoint)
{
	constexpr float accuracy = 100.0f * F_EPS;

	const float a = lAE.x - lAB.x;
	const float b = lAE.y - lAB.y;
	const float A = lBE.x - lBB.x;
	const float B = lBE.y - lBB.y;

	const float d = A * b - B * a;
	if (d < F_EPS && d > -F_EPS)
		return false;

	const float s = ((lBB.y - lAB.y) * a - (lBB.x - lAB.x) * b) / d;

	// check that the point of intersection belongs to [lb2,le2]
	const float maxDiff = maMax(maAbs(A), maAbs(B));
	if (s * maxDiff < -accuracy || (s - 1.0f) * maxDiff > accuracy) 
		return false;

	isectPoint.x = lBB.x + s * A;
	isectPoint.y = lBB.y + s * B;

	// check that the point of intersection belongs to [lb1,le1]
	if (   isectPoint.x < maMin(lAB.x, lAE.x) - accuracy
		|| isectPoint.x > maMax(lAB.x, lAE.x) + accuracy
		|| isectPoint.y < maMin(lAB.y, lAE.y) - accuracy
		|| isectPoint.y > maMax(lAB.y, lAE.y) + accuracy)
	{
		return false;
	}

	return true;
}

bool maLineSegIntersectsCircle2D(const Vector2D& lB, const Vector2D& lE, const Vector2D& center, float radius, FixedArray<Vector2D, 2>& isectPoints)
{
	const Vector2D lineVec = lE - lB;
	const Vector2D f = lB - center;

	const float a = maDot(lineVec, lineVec);
	const float b = 2.0f * maDot(f, lineVec);
	const float c = maDot(f, f) - radius * radius;

	float d = b * b - 4.0f * a * c;
	if (d < 0)
		return false;

	d = maSqrt(d);
	const float t1 = (-b - d) / (2.0f * a);
	const float t2 = (-b + d) / (2.0f * a);

	bool result = false;
	if (t1 >= 0.0f && t1 <= 1.0f)
	{
		result = true;
		isectPoints.append(lB + lineVec * t1);
	}

	if (t2 >= 0.0f && t2 <= 1.0f)
	{
		result = true;
		isectPoints.append(lB + lineVec * t2);
	}

	return result;
}

float maDistancePointPoly2D(const Vector2D& point, ArrayCRef<Vector2D> edgeVerts, Vector2D& normal)
{
	const Vector2D dv = point - edgeVerts[0];
	float d = maLengthSqr(dv);

	normal.x = dv.x;
	normal.y = dv.y;

	float s = 1.0;
	for (int i = 0, j = edgeVerts.numElem() - 1; i < edgeVerts.numElem(); j = i, i++)
	{
		const Vector2D e = edgeVerts[j] - edgeVerts[i];
		const Vector2D w = point - edgeVerts[i];
		const Vector2D b = w - e * maClamp(maDot(w, e) / maDot(e, e), 0.0f, 1.0f);

		const float db = maLengthSqr(b);
		if (db < d)
		{
			d = db;

			normal.x = b.x;
			normal.y = b.y;
		}

		const IVector3D c(point.y >= edgeVerts[i].y, point.y < edgeVerts[j].y, e.x * w.y > e.y * w.x);
		if (c.x && c.y && c.z || (!c.x && !c.y && !c.z))
			s *= -1;
	}
	d = maSqrt(d);

	normal *= 1.0f / d;
	normal *= s;
	return d * s;
}

float maDistanceLineLine(const Vector3D& lB1, const Vector3D& lE1, const Vector3D& lB2, const Vector3D& lE2)
{
	const Vector3D dir1 = lE1 - lB1;
	const Vector3D dir2 = lE2 - lB2;

	const float detLm = dir1.x * dir2.y - dir1.y * dir2.x;
	const float detMn = dir1.y * dir2.z - dir1.z * dir2.y;
	const float detNl = dir1.z * dir2.x - dir1.x * dir2.z;

	const float f = maSqr(detLm) + maSqr(detMn) + maSqr(detNl);
	if (maAbs(f) <= 0.0001f)
	{
		// lines are parallel
		const Vector3D c = maCross(lB2 - lB1, maNormalize(dir1));
		return maLength(c);
	}

	// lines are not parallel
	const float det = (lB1.x - lB2.x) * detMn +
		(lB1.y - lB2.y) * detNl +
		(lB1.z - lB2.z) * detLm;

	return maSqrt(maSqr(det) / f);
}

float maDistanceLineSegLineSeg(const Vector3D& L0, const Vector3D& L1, const Vector3D& S0, const Vector3D& S1, float* Lt, Vector3D* Ln, float* St, Vector3D* Sn)
{
	// dist3D_Segment_to_Segment based on code by Dan Sunday
	// Copyright 2001, softSurfer
	const Vector3D u = L1 - L0;
	const Vector3D v = S1 - S0;
	const Vector3D w = L0 - S0;

	const float a = maDot(u, u);
	const float b = maDot(u, v);
	const float c = maDot(v, v);
	const float d = maDot(u, w);
	const float e = maDot(v, w);

	const float D = a * c - b * b;
	float sN = 0.0f;
	float sD = D;
	float tN = 0.0f;
	float tD = D;

	// compute the line parameters of the two closest points
	if (D < F_EPS) // the lines are almost parallel
	{
		sN = 0.0;
		tN = e;
		tD = c;
		sD = c;
	}
	else                  // get the closest points on the infinite lines
	{
		sN = (b * e - c * d);
		tN = (a * e - b * d);
		if (sN < 0)       // sc < 0 => the s=0 edge is visible
		{
			sN = 0.0;
			tN = e;
			tD = c;
		}
		else if (sN > sD)  // sc > 1 => the s=1 edge is visible
		{
			sN = sD;
			tN = e + b;
			tD = c;
		}
	}

	if (tN < 0)           // tc < 0 => the t=0 edge is visible
	{
		tN = 0.0;
		// recompute sc for this edge
		if (-d < 0)
		{
			sN = 0.0;
		}
		else if (-d > a)
		{
			sN = sD;
		}
		else
		{
			sN = -d;
			sD = a;
		}
	}
	else if (tN > tD)      // tc > 1 => the t=1 edge is visible
	{
		tN = tD;

		// recompute sc for this edge
		if ((-d + b) < 0)
		{
			sN = 0;
		}
		else if ((-d + b) > a)
		{
			sN = sD;
		}
		else
		{
			sN = (-d + b);
			sD = a;
		}
	}
	// finally do the division to get sc and tc
	const float sc = sN / sD;
	const float tc = tN / tD;

	const Vector3D ln = L0 + u * sc;
	const Vector3D sn = S0 + v * tc;

	if (Ln) *Ln = ln;
	if (Sn) *Sn = sn;
	if (Lt) *Lt = sc;
	if (St) *St = tc;

	return maDistance(ln, sn);
}

float maDistanceSegSeg2D(const Vector2D& sA0, const Vector2D& sA1, const Vector2D& sB0, const Vector2D& sB1, float* outFA, float* outFB)
{
	// dist3D_Segment_to_Segment by Dan Sunday reduced to the plane, the 2D variant of
	// DistanceLineSegLineSeg
	const Vector2D u = sA1 - sA0;
	const Vector2D v = sB1 - sB0;
	const Vector2D w = sA0 - sB0;

	const float a = maDot(u, u);
	const float b = maDot(u, v);
	const float c = maDot(v, v);
	const float d = maDot(u, w);
	const float e = maDot(v, w);

	// the degenerate segments keep their start as the closest point
	if (a < F_EPS && c < F_EPS)
	{
		if (outFA) *outFA = 0.0f;
		if (outFB) *outFB = 0.0f;
		return maLength(w);
	}
	if (c < F_EPS) // B is a point, its projection on A
	{
		const float s = maClamp(-d / a, 0.0f, 1.0f);
		if (outFA) *outFA = s;
		if (outFB) *outFB = 0.0f;
		return maLength(maLerp(sA0, sA1, s) - sB0);
	}

	const float D = a * c - b * b;
	float sN = 0.0f;
	float sD = D;
	float tN = 0.0f;
	float tD = D;

	if (D < F_EPS) // the segments are almost parallel
	{
		sN = 0.0f;
		tN = e;
		tD = c;
		sD = c;
	}
	else                  // get the closest points on the infinite lines
	{
		sN = (b * e - c * d);
		tN = (a * e - b * d);
		if (sN < 0.0f)    // sc < 0 => the s=0 edge is visible
		{
			sN = 0.0f;
			tN = e;
			tD = c;
		}
		else if (sN > sD) // sc > 1 => the s=1 edge is visible
		{
			sN = sD;
			tN = e + b;
			tD = c;
		}
	}

	if (tN < 0.0f)        // tc < 0 => the t=0 edge is visible
	{
		tN = 0.0f;
		// recompute sc for this edge
		if (-d < 0.0f)
		{
			sN = 0.0f;
		}
		else if (-d > a)
		{
			sN = sD;
		}
		else
		{
			sN = -d;
			sD = a;
		}
	}
	else if (tN > tD)     // tc > 1 => the t=1 edge is visible
	{
		tN = tD;
		// recompute sc for this edge
		if ((-d + b) < 0.0f)
		{
			sN = 0.0f;
		}
		else if ((-d + b) > a)
		{
			sN = sD;
		}
		else
		{
			sN = (-d + b);
			sD = a;
		}
	}

	// finally do the division to get sc and tc
	const float sc = (maAbs(sD) > F_EPS) ? sN / sD : 0.0f;
	const float tc = (maAbs(tD) > F_EPS) ? tN / tD : 0.0f;

	if (outFA) *outFA = sc;
	if (outFB) *outFB = tc;

	return maLength(maLerp(sA0, sA1, sc) - maLerp(sB0, sB1, tc));
}

static float ConvexOrient2D(const Vector2D& o, const Vector2D& a, const Vector2D& b)
{
	return maCross(a - o, b - o);
}

void maConvexHull2D(Array<Vector2D>& points, Array<Vector2D>& hull)
{
	const int n = points.numElem();
	if (n < 3)
		return;
	int k = 0;

	hull.assureSize(2 * n);

	// sort points lexicographically
	arraySort(points, [](const Vector2D& a, const Vector2D& b) {
		int cmp = sortCompare(a.x, b.x);
		return cmp == 0 ? sortCompare(a.y, b.y) : cmp;
	});

	// lower hull
	for (int i = 0; i < n; ++i)
	{
		while (k >= 2 && ConvexOrient2D(hull[k - 2], hull[k - 1], points[i]) <= F_EPS)
			--k;
		hull[k++] = points[i];
	}
	// upper hull
	for (int i = n - 2, t = k + 1; i >= 0; --i)
	{
		while (k >= t && ConvexOrient2D(hull[k - 2], hull[k - 1], points[i]) <= F_EPS)
			--k;
		hull[k++] = points[i];
	}
	hull.setNum(k - 1);
}

float maPolygonSignedArea2D(ArrayCRef<Vector2D> points)
{
	const int numPoints = points.numElem();
	if (numPoints < 3)
		return 0.0f;

	// shoelace formula
	float doubleArea = 0.0f;
	for (int i = 0, j = numPoints - 1; i < numPoints; j = i++)
		doubleArea += points[j].x * points[i].y - points[i].x * points[j].y;

	return doubleArea * 0.5f;
}

bool maIsPointInPolygon2D(ArrayCRef<Vector2D> points, const Vector2D& point)
{
	const int numPoints = points.numElem();
	if (numPoints < 3)
		return false;

	// crossings of the ray from the point along +X
	bool inside = false;
	for (int i = 0, j = numPoints - 1; i < numPoints; j = i++)
	{
		const Vector2D& a = points[i];
		const Vector2D& b = points[j];
		if ((a.y > point.y) != (b.y > point.y) && point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)
			inside = !inside;
	}
	return inside;
}

// the turn tolerance relative to the polygon size
static float polygonTurnEps2D(ArrayCRef<Vector2D> points)
{
	AARectangle bounds;
	for (const Vector2D& point : points)
		bounds.AddVertex(point);
	return maMax(maLengthSqr(bounds.GetSize()), 1.0f) * 1e-6f;
}

bool maPolygonTriangulate2D(ArrayCRef<Vector2D> points, Array<int>& outIndices)
{
	outIndices.clear();

	const int numPoints = points.numElem();
	const float signedArea = maPolygonSignedArea2D(points);
	if (numPoints < 3 || maAbs(signedArea) < F_EPS)
		return false;

	const float eps = polygonTurnEps2D(points);

	// working in the positive winding
	Array<int> remaining(PP_SL);
	remaining.reserve(numPoints);
	for (int i = 0; i < numPoints; ++i)
		remaining.append(signedArea > 0.0f ? i : numPoints - 1 - i);

	auto isInsideTriangle = [&](int a, int b, int c, int pointIdx) {
		const Vector2D& p = points[pointIdx];
		if (maDistanceSqr(p, points[a]) < eps || maDistanceSqr(p, points[b]) < eps || maDistanceSqr(p, points[c]) < eps)
			return false;

		return ConvexOrient2D(points[a], points[b], p) >= -eps
			&& ConvexOrient2D(points[b], points[c], p) >= -eps
			&& ConvexOrient2D(points[c], points[a], p) >= -eps;
	};

	// ear clipping, a collinear point is dropped when there is no ear
	while (remaining.numElem() > 3)
	{
		const int count = remaining.numElem();
		int earIdx = -1;
		int collinearIdx = -1;
		for (int i = 0; i < count && earIdx == -1; ++i)
		{
			const int a = remaining[(i + count - 1) % count];
			const int b = remaining[i];
			const int c = remaining[(i + 1) % count];

			const float turn = ConvexOrient2D(points[a], points[b], points[c]);
			if (turn <= eps)
			{
				if (turn >= -eps && collinearIdx == -1)
					collinearIdx = i;
				continue;
			}

			bool isEar = true;
			for (int j = 0; j < count && isEar; ++j)
			{
				const int other = remaining[j];
				if (other != a && other != b && other != c && isInsideTriangle(a, b, c, other))
					isEar = false;
			}

			if (isEar)
				earIdx = i;
		}

		if (earIdx == -1 && collinearIdx == -1)
		{
			outIndices.clear();
			return false;
		}

		if (earIdx != -1)
		{
			outIndices.append(remaining[(earIdx + count - 1) % count]);
			outIndices.append(remaining[earIdx]);
			outIndices.append(remaining[(earIdx + 1) % count]);
			remaining.removeIndex(earIdx);
		}
		else
		{
			remaining.removeIndex(collinearIdx);
		}
	}

	if (ConvexOrient2D(points[remaining[0]], points[remaining[1]], points[remaining[2]]) > eps)
	{
		outIndices.append(remaining[0]);
		outIndices.append(remaining[1]);
		outIndices.append(remaining[2]);
	}

	return outIndices.numElem() > 0;
}

bool maPolygonConvexPartition2D(ArrayCRef<Vector2D> points, int maxPartPoints, Array<int>& outPartIndices, Array<int>& outPartSizes)
{
	outPartIndices.clear();
	outPartSizes.clear();

	if (maxPartPoints < 3)
		return false;

	Array<int> triangles(PP_SL);
	if (!maPolygonTriangulate2D(points, triangles))
		return false;

	const float eps = polygonTurnEps2D(points);

	using Part = FixedArray<int, 64>;
	Array<Part> parts(PP_SL);
	for (int i = 0; i < triangles.numElem(); i += 3)
	{
		Part& triangle = parts.append();
		triangle.append(triangles[i]);
		triangle.append(triangles[i + 1]);
		triangle.append(triangles[i + 2]);
	}

	auto isConvex = [&](const Part& part) {
		const int count = part.numElem();
		for (int i = 0; i < count; ++i)
		{
			if (ConvexOrient2D(points[part[i]], points[part[(i + 1) % count]], points[part[(i + 2) % count]]) < -eps)
				return false;
		}
		return true;
	};

	// merging the parts over their shared diagonals while they stay convex
	const int maxPoints = maMin(maxPartPoints, Part().numAllocated());
	bool merged = true;
	while (merged)
	{
		merged = false;
		for (int p = 0; p < parts.numElem() && !merged; ++p)
		{
			for (int q = p + 1; q < parts.numElem() && !merged; ++q)
			{
				const Part& partP = parts[p];
				const Part& partQ = parts[q];
				const int countP = partP.numElem();
				const int countQ = partQ.numElem();
				if (countP + countQ - 2 > maxPoints)
					continue;

				// the diagonal goes u -> v in P and v -> u in Q
				for (int i = 0; i < countP && !merged; ++i)
				{
					const int u = partP[i];
					const int v = partP[(i + 1) % countP];
					for (int j = 0; j < countQ && !merged; ++j)
					{
						if (partQ[j] != v || partQ[(j + 1) % countQ] != u)
							continue;

						// P from v around to u, then Q after u up to v
						Part mergedPart;
						for (int k = 0; k < countP; ++k)
							mergedPart.append(partP[(i + 1 + k) % countP]);
						for (int k = 2; k < countQ; ++k)
							mergedPart.append(partQ[(j + k) % countQ]);

						if (!isConvex(mergedPart))
							break;

						parts[p] = mergedPart;
						parts.fastRemoveIndex(q);
						merged = true;
					}
				}
			}
		}
	}

	for (const Part& part : parts)
	{
		outPartIndices.append(part.ptr(), part.numElem());
		outPartSizes.append(part.numElem());
	}
	return true;
}

bool maPolygonTriangulateMinAngle(ArrayCRef<Vector2D> points2D, ArrayCRef<Vector3D> points3D, Array<int>& outIndices)
{
	static constexpr float AREA_EPS = 0.000001f;

	outIndices.clear();
	const int n = points2D.numElem();
	if (n < 3)
		return false;

	float area = 0.0f;
	for (int i = 0; i < n; ++i)
		area += maCross(points2D[i], points2D[(i + 1) % n]);
	if (maAbs(area) < AREA_EPS)
		return false;

	// counter clockwise in the plane
	const float sign = area > 0.0f ? 1.0f : -1.0f;
	auto area2 = [&](int a, int b, int c) { return maCross(points2D[b] - points2D[a], points2D[c] - points2D[a]) * sign; };
	auto left = [&](int a, int b, int c) { return area2(a, b, c) > AREA_EPS; };
	auto leftOn = [&](int a, int b, int c) { return area2(a, b, c) > -AREA_EPS; };
	auto collinear = [&](int a, int b, int c) { return maAbs(area2(a, b, c)) <= AREA_EPS; };
	auto between = [&](int a, int b, int c) {
		if (!collinear(a, b, c))
			return false;
		const Vector2D ab = points2D[b] - points2D[a];
		const float t = maDot(points2D[c] - points2D[a], ab);
		return t >= 0.0f && t <= maLengthSqr(ab);
	};
	auto intersects = [&](int a, int b, int c, int d) {
		if (!collinear(a, b, c) && !collinear(a, b, d) && !collinear(c, d, a) && !collinear(c, d, b))
			return (left(a, b, c) != left(a, b, d)) && (left(c, d, a) != left(c, d, b));
		return between(a, b, c) || between(a, b, d) || between(c, d, a) || between(c, d, b);
	};
	auto inCone = [&](int a, int b) {
		const int a0 = (a + n - 1) % n;
		const int a1 = (a + 1) % n;
		if (leftOn(a, a1, a0))
			return left(a, b, a0) && left(b, a, a1);
		return !(leftOn(a, b, a1) && leftOn(b, a, a0));
	};
	auto isDiagonal = [&](int a, int b) {
		if (!inCone(a, b) || !inCone(b, a))
			return false;
		for (int k = 0; k < n; ++k)
		{
			const int k1 = (k + 1) % n;
			if (k != a && k1 != a && k != b && k1 != b && intersects(a, b, k, k1))
				return false;
		}
		return true;
	};

	// the triangle quality: minus the largest cosine of its angles, a flat one is the worst
	auto quality = [&](int a, int b, int c) {
		if (!left(a, b, c))
			return -2.0f;

		const Vector3D& pa = points3D[a];
		const Vector3D& pb = points3D[b];
		const Vector3D& pc = points3D[c];
		const float lab = maLength(pb - pa);
		const float lbc = maLength(pc - pb);
		const float lca = maLength(pa - pc);
		if (lab < F_EPS || lbc < F_EPS || lca < F_EPS)
			return -2.0f;

		const float cosA = maDot(pb - pa, pc - pa) / (lab * lca);
		const float cosB = maDot(pa - pb, pc - pb) / (lab * lbc);
		const float cosC = maDot(pa - pc, pb - pc) / (lca * lbc);
		return -maMax(cosA, maMax(cosB, cosC));
	};

	// best[i * n + j]: the quality of the polygon part from i to j closed by the diagonal j - i
	Array<float> best(PP_SL);
	Array<int> splits(PP_SL);
	best.setNum(n * n);
	splits.setNum(n * n);
	for (int i = 0; i < n * n; ++i)
	{
		best[i] = -FLT_MAX;
		splits[i] = -1;
	}
	for (int i = 0; i + 1 < n; ++i)
		best[i * n + i + 1] = FLT_MAX;

	for (int gap = 2; gap < n; ++gap)
	{
		for (int i = 0; i + gap < n; ++i)
		{
			const int j = i + gap;
			if (gap < n - 1 && !isDiagonal(i, j))
				continue;

			float bestQuality = -FLT_MAX;
			int bestSplit = -1;
			for (int k = i + 1; k < j; ++k)
			{
				const float first = best[i * n + k];
				const float second = best[k * n + j];
				if (first == -FLT_MAX || second == -FLT_MAX)
					continue;

				const float value = maMin(maMin(first, second), quality(i, k, j));
				if (value > bestQuality)
				{
					bestQuality = value;
					bestSplit = k;
				}
			}
			best[i * n + j] = bestQuality;
			splits[i * n + j] = bestSplit;
		}
	}

	if (splits[n - 1] == -1)
		return false;

	outIndices.reserve((n - 2) * 3);

	Array<int> stack(PP_SL);
	stack.reserve(n * 2);
	stack.append(0);
	stack.append(n - 1);
	while (stack.numElem())
	{
		const int j = stack.popBack();
		const int i = stack.popBack();
		if (j - i < 2)
			continue;

		const int k = splits[i * n + j];
		outIndices.append(i);
		outIndices.append(k);
		outIndices.append(j);
		stack.append(i);
		stack.append(k);
		stack.append(k);
		stack.append(j);
	}
	return true;
}

void maPolylineMiterOffsets2D(ArrayCRef<Vector2D> points, Array<Vector2D>& outOffsets)
{
	const int numPoints = points.numElem();
	outOffsets.setNum(numPoints);
	if (numPoints < 2)
	{
		for (Vector2D& offset : outOffsets)
			offset = vec2_zero;
		return;
	}

	auto getSegmentDir = [&](int segmentIdx) {
		return maNormalize(points[segmentIdx + 1] - points[segmentIdx]);
	};

	for (int i = 0; i < numPoints; ++i)
	{
		Vector2D dir;
		float miterScale = 1.0f;
		if (i == 0)
			dir = getSegmentDir(0);
		else if (i == numPoints - 1)
			dir = getSegmentDir(numPoints - 2);
		else
		{
			const Vector2D segmentDir = getSegmentDir(i);
			dir = maNormalize(getSegmentDir(i - 1) + segmentDir);
			miterScale = 1.0f / maMax(maDot(dir, segmentDir), 0.5f);
		}

		outOffsets[i] = Vector2D(dir.y, -dir.x) * miterScale;
	}
}

float maRectangleAlongAxisSeparation(
	const Vector2D& pos, const Vector2D& axis, float extent,
	const Vector2D& otherDir, const Vector2D& otherPerpDir, const Vector2D& otherExtents)
{
	float result = maAbs(static_cast<double>(maDot(pos, axis))) - extent;
	result -= maAbs(static_cast<double>(maDot(otherDir, axis) * otherExtents[0]));
	result -= maAbs(static_cast<double>(maDot(otherPerpDir, axis) * otherExtents[1]));
	return result; 
}

float maRectangleRectangleSeparation(
	const Vector2D& position0, const Vector2D& dir0, const Vector2D& perp0, const Vector2D& extents0,
	const Vector2D& position1, const Vector2D& dir1, const Vector2D& perp1, const Vector2D& extents1)
{
	const Vector2D localPosition = position0 - position1;
	float result = maRectangleAlongAxisSeparation(localPosition, dir0, extents0[0], dir1, perp1, extents1);
	result = maMax(result, maRectangleAlongAxisSeparation(localPosition, perp0, extents0[1], dir1, perp1, extents1));
	result = maMax(result, maRectangleAlongAxisSeparation(localPosition, dir1, extents1[0], dir0, perp0, extents0));
	result = maMax(result, maRectangleAlongAxisSeparation(localPosition, perp1, extents1[1], dir0, perp0, extents0));

	return result;
}

// converts angles in [-180, 180] in Radians
float maConstrainAnglePI(float x)
{
	// NOTE: we add full circle to ensure that values close to -2PI work alright
	return maMod(x + M_PI_F + M_PI_2_F, M_PI_2_F) - M_PI_F;
}

// normalizes angles in [-180, 180]
float maConstrainAngle180(float x)
{
	// NOTE: we add full circle to ensure that values close to -360 work alright
	return maMod(x + 180.0f + 360.0f, 360.0f) - 180.0f;
}

// normalizes angles vector in [-180, 180]
Vector3D maNormalizeAngles180(const Vector3D& angles)
{
	Vector3D ang;

	ang.x = maConstrainAngle180(angles.x);
	ang.y = maConstrainAngle180(angles.y);
	ang.z = maConstrainAngle180(angles.z);

	return ang;
}


// computes angle difference (degrees)
float maAngleDiff(float a, float b)
{
	return maConstrainAngle180(b - a);
}

// computes angle difference (Radians)
float maAngleDiffRad(float a, float b)
{
	return maConstrainAnglePI(b - a);
}

float VecAngleDiffCos(const Vector2D& v1, const Vector2D& v2)
{
	const float len2 = (v1.x * v1.x + v1.y * v1.y) * (v2.x * v2.x + v2.y * v2.y);
	if (len2 < F_EPS)
		return 1.0f;

	return maClamp((v1.x * v2.x + v1.y * v2.y) / maSqrt(len2), -1.0f, 1.0f);
}

float maVecAngleDiff(const Vector2D& v1, const Vector2D& v2)
{
	return maAngleDiffRad(maAtan2(v1.x, v1.y), maAtan2(v2.x, v2.y));
}

// computes angles difference (degrees)
Vector3D maAnglesDiff(const Vector3D& a, const Vector3D& b)
{
	Vector3D angDiff;

	angDiff.x = maAngleDiff(a.x, b.x);
	angDiff.y = maAngleDiff(a.y, b.y);
	angDiff.z = maAngleDiff(a.z, b.z);

	return angDiff;
}

/*
The number of bits of precision per color channel are log_2(c_precision),
in this case 7 bits per color, or 21 bits total.

A c_precision of 128 fits within 7 base-10 digits.

NOTE: an IEEE 754 float can only express 7 digits exactly for all digits.
*/
const float c_precision = 128.0;
const float c_precisionp1 = c_precision + 1.0;

float maPackNormal(const Vector3D& normal)
{
	const Vector3D n = maClamp(normal, 0.0f, 1.0f);
	return maFloor(n.x * c_precision + 0.5)
		+ maFloor(n.y * c_precision + 0.5) * c_precisionp1
		+ maFloor(n.z * c_precision + 0.5) * c_precisionp1 * c_precisionp1;
}

Vector3D maUnpackNormal(float value)
{
	Vector3D normal;
	normal.x = maMod(value, c_precisionp1) / c_precision;
	normal.y = maMod(maFloor(value / c_precisionp1), c_precisionp1) / c_precision;
	normal.z = maFloor(static_cast<double>(value / (c_precisionp1 * c_precisionp1))) / c_precision;
	return normal;
}