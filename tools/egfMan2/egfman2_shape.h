//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - convex collision shapes made from the model geometry
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "egf/physmodel.h"

struct StudioPhysData;

// a model in the shape functions is a triangle list: three positions per triangle

// The sides of a car body in the top view: the convex outline of the model between two heights,
// the same on both sides. The mirrors are above the band of the heights.
struct EGFManBodyOutline
{
	Array<maVec2>	side{ PP_SL };		// (z, half width), z grows

	float			GetHalfWidth(float z) const;
};

struct EGFManCarShapeParams
{
	float	bodyTop{ 0.45f };		// the top of the body band, part of the model height
	float	tolerance{ 0.01f };		// the points closer to the outline are dropped, meters
};

// a convex part of a shape, or the mesh of a concave one
struct EGFManShapePart
{
	Array<maVec3>	points{ PP_SL };
	Array<int>		indices{ PP_SL };
};

// the convex hull as outward triangles of the point indices, the points inside have no triangles;
// false when the points have no volume
bool	EGFManBuildHull(ArrayCRef<maVec3> points, Array<int>& outIndices);

// drops the points that are not on the hull, the indices are of the kept points
bool	EGFManBuildHullPoints(Array<maVec3>& points, Array<int>& outIndices);

// joins the same points; the triangles that lose their area are left out
void	EGFManWeldPoints(ArrayCRef<maVec3> vertices, ArrayCRef<int> indices, Array<maVec3>& points, Array<int>& outIndices);

// drops the points without triangles, returns false when there are no triangles
bool	EGFManRemoveUnusedPoints(Array<maVec3>& points, Array<int>& indices);

// the surface of the model as a mesh of about maxTriangles
void	EGFManMakeMeshShape(ArrayCRef<maVec3> model, int maxTriangles, Array<maVec3>& points, Array<int>& outIndices);

// the outline of the (z, half width) points
void	EGFManMakeOutlineSide(ArrayCRef<maVec2> points, float tolerance, EGFManBodyOutline& outline);
void	EGFManMakeBodyOutline(ArrayCRef<maVec3> model, const EGFManCarShapeParams& params, EGFManBodyOutline& outline);

void	EGFManMakeBoxShape(ArrayCRef<maVec3> model, Array<maVec3>& points);

// the hull of at most maxPoints model vertices, the farthest ones from the hull are added first
void	EGFManMakeHullShape(ArrayCRef<maVec3> model, int maxPoints, bool symmetric, Array<maVec3>& points);

// vertical walls along the body outline from the bottom of the model, raised at the bumpers, to the
// top of its sides; the roof is a ring of its own. Symmetric, the mirrors are left out
void	EGFManMakeCarShape(ArrayCRef<maVec3> model, const EGFManCarShapeParams& params, Array<maVec3>& points);

// The body and the cabin of a car as two convex shapes, the cabin goes a little into the body. The
// cabin is between the bends of the side view at the bottom of the front and the rear window, it has
// at most cabinPoints and the bottom under them. The mirrors and the wheel arches are left out. False when the car has no
// cabin above the body (a bus, a trailer).
bool	EGFManMakeCarBodyCabin(ArrayCRef<maVec3> model, const EGFManCarShapeParams& params, int cabinPoints, Array<maVec3>& bodyPoints, Array<maVec3>& cabinHull);

// the section of the triangles as line segments (point pairs), axis is of the plane normal
void	EGFManMakeSection(ArrayCRef<maVec3> triangles, int axis, float position, Array<maVec3>& lines);

// Writes the .pod of physData with the shapes of the object replaced by the parts; the other objects
// and the joints stay. The mass center follows the shape only when it was the center of the shape
// bounds, as the compiler sets it. Without physics objects writes one object of the parts.
bool	EGFManSavePhysShape(const char* fileName, const StudioPhysData& physData, int objectIdx, EPhysShapeType type, ArrayCRef<EGFManShapePart> parts);
