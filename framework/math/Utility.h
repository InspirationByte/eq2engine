//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Math additional utilites
//////////////////////////////////////////////////////////////////////////////////

#pragma once

int maHashVector2D(const Vector2D& v, float tolerance);
int maHashVector3D(const Vector3D& v, float tolerance);

float maSnapFloat(float grid_spacing, float val);
Vector3D maSnapVector(float grid_spacing, const Vector3D& vector);

bool maPointToScreen(const Vector3D& point, Vector2D& screen, const Matrix4x4& worldToScreen, const Vector2D &screenDims);
bool maPointToScreen(const Vector3D& point, Vector3D& screen, const Matrix4x4& worldToScreen, const Vector2D &screenDims);
void maScreenToDirection(const Vector2D& pointOnScreen, const Vector2D& screenSize, 
					   const Vector3D& cameraPosition, const Matrix4x4& proj, const Matrix4x4& view, bool isOrthogonal, 
	                   Vector3D& start, Vector3D& dir);

void maScreenFrustum(const AARectangle& rect, const Vector2D& screenSize,
				   const Matrix4x4& proj, const Matrix4x4& view,
				   Volume& frustum);

//---------------------------------------------------------------------------------

// uv point from triangle and 3d position
Vector2D maUVFromPointOnTriangle( const Vector3D& p1, const Vector3D& p2, const Vector3D& p3,
								const Vector2D &uv1, const Vector2D &uv2, const Vector2D &uv3,
								const Vector3D &point);
// point from triangle and uv position
Vector3D maPointFromUVOnTriangle( const Vector3D& v1, const Vector3D& v2, const Vector3D& v3,
								const Vector3D& t1, const Vector3D& t2, const Vector3D& t3,
								const Vector2D& p);

// point in cone
bool maIsPointInCone(const Vector3D &pt, const Vector3D &origin, const Vector3D &axis, float cosAngle, float coneLength );

// checks triangle-ray intersection
bool maIsRayIntersectsTriangle(const Vector3D& pt1, const Vector3D& pt2, const Vector3D& pt3, 
								const Vector3D& linept, const Vector3D& vect, 
								float& fraction, bool doTwoSided = false);

// perform plane against triangle intersection returning two points
bool maPlaneTriangleIntersection(const Plane& plane, const Vector3D verts[3], FixedArray<Vector3D, 2>& isectPoints);

//---------------------------------------------------------------------------------

bool maLineIntersectsLine2D(const Vector2D& lAB, const Vector2D& lAE, const Vector2D& lBB, const Vector2D& lBE, Vector2D& isectPoint);
bool maLineSegIntersectsLineSeg2D(const Vector2D& lAB, const Vector2D& lAE, const Vector2D& lBB, const Vector2D& lBE, Vector2D& isectPoint);
bool maLineSegIntersectsCircle2D(const Vector2D& lB, const Vector2D& lE, const Vector2D& center, float radius, FixedArray<Vector2D, 2>& isectPoints);
float maDistancePointPoly2D(const Vector2D& point, ArrayCRef<Vector2D> edgeVerts, Vector2D& normal);

float maDistanceLineLine(const Vector3D& lB1, const Vector3D& lE1, const Vector3D& lB2, const Vector3D& lE2);
float maDistanceLineSegLineSeg(const Vector3D& L0, const Vector3D& L1, const Vector3D& S0, const Vector3D& S1, float* Lt = nullptr, Vector3D* Ln = nullptr, float* St = nullptr, Vector3D* Sn = nullptr);

// distance between the two segments in the plane, the fractions of the closest points along them
// (Dan Sunday's segment to segment distance, the degenerate segments keep their start)
float maDistanceSegSeg2D(const Vector2D& sA0, const Vector2D& sA1, const Vector2D& sB0, const Vector2D& sB1, float* outFA = nullptr, float* outFB = nullptr);

//---------------------------------------------------------------------------------

void maConvexHull2D(Array<Vector2D>& points, Array<Vector2D>& out);

// signed area of the closed polygon: positive when its points go counter-clockwise with X to the right
// and Y up (clockwise when Y goes down, as on screen), the hull of ConvexHull2D is positive
float maPolygonSignedArea2D(ArrayCRef<Vector2D> points);

// the point is inside the closed polygon of any winding (even-odd rule), false for less than 3 points
bool maIsPointInPolygon2D(ArrayCRef<Vector2D> points, const Vector2D& point);

// splits the simple polygon (any winding, no self crossings) into triangles by ear clipping: outIndices holds
// three polygon point indices per triangle, the triangles have a positive PolygonSignedArea2D. A collinear
// point stays a triangle point while the polygon has an ear, else it is dropped and lies on a triangle edge.
// False when the polygon is degenerate or crosses itself, outIndices is empty then
bool maPolygonTriangulate2D(ArrayCRef<Vector2D> points, Array<int>& outIndices);

// splits the simple polygon into the most even triangles: the smallest triangle angle, measured on points3D,
// is as big as it can be, the diagonals go inside the polygon on points2D (any winding; the points of a
// steep or curved polygon can go there by their lengths across and along it). Unlike PolygonTriangulate2D
// (fast ear clipping, any triangles that fit) it picks the triangles by their shape in 3D, with n^3 time
// and n^2 memory, for polygons of a few tens of points. outIndices holds three point indices per
// triangle. False when the polygon is degenerate or no diagonals make it (it crosses itself)
bool maPolygonTriangulateMinAngle(ArrayCRef<Vector2D> points2D, ArrayCRef<Vector3D> points3D, Array<int>& outIndices);

// splits the simple polygon (any winding, no self crossings) into convex parts of at most maxPartPoints
// points: ear clipping, then the diagonals are removed while the merged parts stay convex (Hertel-Mehlhorn).
// outPartIndices holds the polygon point indices of the parts one after another, outPartSizes their
// counts; the parts have a positive PolygonSignedArea2D, collinear points may be dropped.
// False when the polygon is degenerate or crosses itself, the outputs are empty then
bool maPolygonConvexPartition2D(ArrayCRef<Vector2D> points, int maxPartPoints, Array<int>& outPartIndices, Array<int>& outPartSizes);

// offsets of the polyline points across it for a strip of unit half width: the normal (dir.y, -dir.x) of
// the segment direction at the ends, along the bisector at a bend and longer there to keep the strip
// width (the scale is limited to 2 at sharp bends); zero offsets for a polyline of less than 2 points
void maPolylineMiterOffsets2D(ArrayCRef<Vector2D> points, Array<Vector2D>& outOffsets);

//---------------------------------------------------------------------------------

float maRectangleAlongAxisSeparation(const Vector2D& pos, const Vector2D& axis, float extent,
	const Vector2D& otherDir, const Vector2D& otherPerpDir, const Vector2D& otherExtents);

// Returns separation distance (negative = rectangles overlapping)
float maRectangleRectangleSeparation(
	const Vector2D& position0, const Vector2D& direction0, const Vector2D& perp0, const Vector2D& extents0,
	const Vector2D& position1, const Vector2D& direction1, const Vector2D& perp1, const Vector2D& extents1);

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
Vector3D maNormalizeAngles180(const Vector3D& angles);

// computes angle difference (degrees)
float maAngleDiff(float a, float b);

// computes angle difference (Radians)
float maAngleDiffRad(float a, float b);

// computes angles difference (degrees)
Vector3D maAnglesDiff(const Vector3D& a, const Vector3D& b);

// computes angles difference between two 2D direction vectors (degrees)
float maVecAngleDiff(const Vector2D& dirA, const Vector2D& dirB);

float maPackNormal(const Vector3D& normal);
Vector3D maUnpackNormal(float value);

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