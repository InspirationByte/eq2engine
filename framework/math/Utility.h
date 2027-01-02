//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Math additional utilites
//////////////////////////////////////////////////////////////////////////////////

#pragma once

int maHashVector2D(const maVec2& v, float tolerance);
int maHashVector3D(const maVec3& v, float tolerance);

float maSnapFloat(float grid_spacing, float val);
maVec3 maSnapVector(float grid_spacing, const maVec3& vector);

bool maPointToScreen(const maVec3& point, maVec2& screen, const maMat4& worldToScreen, const maVec2 &screenDims);
bool maPointToScreen(const maVec3& point, maVec3& screen, const maMat4& worldToScreen, const maVec2 &screenDims);
void maScreenToDirection(const maVec2& pointOnScreen, const maVec2& screenSize, 
					   const maVec3& cameraPosition, const maMat4& proj, const maMat4& view, bool isOrthogonal, 
	                   maVec3& start, maVec3& dir);

void maScreenFrustum(const maRect& rect, const maVec2& screenSize,
				   const maMat4& proj, const maMat4& view,
				   maVolume& frustum);

//---------------------------------------------------------------------------------

// uv point from triangle and 3d position
maVec2 maUVFromPointOnTriangle( const maVec3& p1, const maVec3& p2, const maVec3& p3,
								const maVec2 &uv1, const maVec2 &uv2, const maVec2 &uv3,
								const maVec3 &point);
// point from triangle and uv position
maVec3 maPointFromUVOnTriangle( const maVec3& v1, const maVec3& v2, const maVec3& v3,
								const maVec3& t1, const maVec3& t2, const maVec3& t3,
								const maVec2& p);

// point in cone
bool maIsPointInCone(const maVec3 &pt, const maVec3 &origin, const maVec3 &axis, float cosAngle, float coneLength );

// checks triangle-ray intersection
bool maIsRayIntersectsTriangle(const maVec3& pt1, const maVec3& pt2, const maVec3& pt3, 
								const maVec3& linept, const maVec3& vect, 
								float& fraction, bool doTwoSided = false);

// perform plane against triangle intersection returning two points
bool maPlaneTriangleIntersection(const maPlane& plane, const maVec3 verts[3], FixedArray<maVec3, 2>& isectPoints);

//---------------------------------------------------------------------------------

bool maLineIntersectsLine2D(const maVec2& lAB, const maVec2& lAE, const maVec2& lBB, const maVec2& lBE, maVec2& isectPoint);
bool maLineSegIntersectsLineSeg2D(const maVec2& lAB, const maVec2& lAE, const maVec2& lBB, const maVec2& lBE, maVec2& isectPoint);
bool maLineSegIntersectsCircle2D(const maVec2& lB, const maVec2& lE, const maVec2& center, float radius, FixedArray<maVec2, 2>& isectPoints);
float maDistancePointPoly2D(const maVec2& point, ArrayCRef<maVec2> edgeVerts, maVec2& normal);

float maDistanceLineLine(const maVec3& lB1, const maVec3& lE1, const maVec3& lB2, const maVec3& lE2);
float maDistanceLineSegLineSeg(const maVec3& L0, const maVec3& L1, const maVec3& S0, const maVec3& S1, float* Lt = nullptr, maVec3* Ln = nullptr, float* St = nullptr, maVec3* Sn = nullptr);

// distance from the point to the segment in the plane
float maDistancePointSeg2D(const maVec2& point, const maVec2& start, const maVec2& end);

// distance between the two segments in the plane, the fractions of the closest points along them
// (Dan Sunday's segment to segment distance, the degenerate segments keep their start)
float maDistanceSegSeg2D(const maVec2& sA0, const maVec2& sA1, const maVec2& sB0, const maVec2& sB1, float* outFA = nullptr, float* outFB = nullptr);

//---------------------------------------------------------------------------------

void maConvexHull2D(Array<maVec2>& points, Array<maVec2>& out);

// signed area of the closed polygon: positive when its points go counter-clockwise with X to the right
// and Y up (clockwise when Y goes down, as on screen), the hull of ConvexHull2D is positive
float maPolygonSignedArea2D(ArrayCRef<maVec2> points);

// the point is inside the closed polygon of any winding (even-odd rule), false for less than 3 points
bool maIsPointInPolygon2D(ArrayCRef<maVec2> points, const maVec2& point);

// splits the simple polygon (any winding, no self crossings) into triangles by ear clipping: outIndices holds
// three polygon point indices per triangle, the triangles have a positive PolygonSignedArea2D. A collinear
// point stays a triangle point while the polygon has an ear, else it is dropped and lies on a triangle edge.
// False when the polygon is degenerate or crosses itself, outIndices is empty then
bool maPolygonTriangulate2D(ArrayCRef<maVec2> points, Array<int>& outIndices);

// splits the simple polygon into the most even triangles: the smallest triangle angle, measured on points3D,
// is as big as it can be, the diagonals go inside the polygon on points2D (any winding; the points of a
// steep or curved polygon can go there by their lengths across and along it). Unlike PolygonTriangulate2D
// (fast ear clipping, any triangles that fit) it picks the triangles by their shape in 3D, with n^3 time
// and n^2 memory, for polygons of a few tens of points. outIndices holds three point indices per
// triangle. False when the polygon is degenerate or no diagonals make it (it crosses itself)
bool maPolygonTriangulateMinAngle(ArrayCRef<maVec2> points2D, ArrayCRef<maVec3> points3D, Array<int>& outIndices);

// splits the simple polygon (any winding, no self crossings) into convex parts of at most maxPartPoints
// points: ear clipping, then the diagonals are removed while the merged parts stay convex (Hertel-Mehlhorn).
// outPartIndices holds the polygon point indices of the parts one after another, outPartSizes their
// counts; the parts have a positive PolygonSignedArea2D, collinear points may be dropped.
// False when the polygon is degenerate or crosses itself, the outputs are empty then
bool maPolygonConvexPartition2D(ArrayCRef<maVec2> points, int maxPartPoints, Array<int>& outPartIndices, Array<int>& outPartSizes);

// offsets of the polyline points across it for a strip of unit half width: the normal (dir.y, -dir.x) of
// the segment direction at the ends, along the bisector at a bend and longer there to keep the strip
// width (the scale is limited to 2 at sharp bends); zero offsets for a polyline of less than 2 points
void maPolylineMiterOffsets2D(ArrayCRef<maVec2> points, Array<maVec2>& outOffsets);

//---------------------------------------------------------------------------------

float maRectangleAlongAxisSeparation(const maVec2& pos, const maVec2& axis, float extent,
	const maVec2& otherDir, const maVec2& otherPerpDir, const maVec2& otherExtents);

// Returns separation distance (negative = rectangles overlapping)
float maRectangleRectangleSeparation(
	const maVec2& position0, const maVec2& direction0, const maVec2& perp0, const maVec2& extents0,
	const maVec2& position1, const maVec2& direction1, const maVec2& perp1, const maVec2& extents1);

//---------------------------------------------------------------------------------

// Compute normal of triangle
template <typename T>
void maComputeTriangleNormal(const TVec3D<T>& v0, const TVec3D<T>& v1, const TVec3D<T>& v2, TVec3D<T>& normal);

// Compute a TBN space for triangle
template <typename T, typename T2>
void maComputeTriangleTBN(const TVec3D<T>& v0, const TVec3D<T>& v1, const TVec3D<T>& v2, 
						const TVec2D<T2>& t0, const TVec2D<T2>& t1, const TVec2D<T2>& t2, 
						TVec3D<T>& normal, TVec3D<T>& tangent, TVec3D<T>& binormal);

// returns triangle area
template <typename T>
float maComputeTriangleArea(const TVec3D<T>& v0, const TVec3D<T>& v1, const TVec3D<T>& v2);

#include "TriangleUtil.inl"

//---------------------------------------------------------------------------------

// converts angles in [-180, 180] in Radians
float maConstrainAnglePI(float x);

// converts angles in [-180, 180]
float maConstrainAngle180(float x);

// normalizes angles vector in [-180, 180]
maVec3 maNormalizeAngles180(const maVec3& angles);

// computes angle difference (degrees)
float maAngleDiff(float a, float b);

// computes angle difference (Radians)
float maAngleDiffRad(float a, float b);

// computes angles difference (degrees)
maVec3 maAnglesDiff(const maVec3& a, const maVec3& b);

// computes angles difference between two 2D direction vectors (degrees)
float maVecAngleDiff(const maVec2& dirA, const maVec2& dirB);

float maPackNormal(const maVec3& normal);
maVec3 maUnpackNormal(float value);

// Fourier square wave function
template <int N>
inline float maSquareWave( float x )
{
	float val = 0.0;

	for(float i = 0; i < N; i++)
	{
		const float v1 = (1+2.0f*i);
		const float v2 = (i+i+1)*2.0f;
		val += (1.0f / v1) * maSin(v2*x);
	}

	return val;
}

// torsional spring function with zero offset
template<typename T>
inline void maSpringFunction(T& value, T& velocity, float constant, float damping, float fDt)
{
	value += velocity * fDt;

	const float dampingFactor = maMax(0.0f, 1.0f - (damping * fDt));
	velocity *= dampingFactor;

	// torsional spring
	const float springForceMagnitude = constant * fDt;
	velocity -= value * maClamp(springForceMagnitude, 0.0f, 2.0f);
}