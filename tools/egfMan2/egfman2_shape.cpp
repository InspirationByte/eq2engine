//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - convex collision shapes made from the model geometry
//////////////////////////////////////////////////////////////////////////////////

#include <LinearMath/btConvexHullComputer.h>
#include <meshoptimizer.h>

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "math/Utility.h"
#include "egf/model.h"
#include "egf/EGFPhysicsGenerator.h"
#include "egfman2_shape.h"

static constexpr float s_shapeMinVolume = 1e-5f;		// cubic meters
static constexpr float s_shapeSampleStep = 0.03f;		// the distance between the samples of a triangle
static constexpr float s_shapeProfileStepY = 0.02f;		// the cells of the side profile
static constexpr float s_shapeProfileStepZ = 0.08f;
static constexpr float s_shapeSideWidth = 0.9f;			// the side ends where the body is narrower than this part of its width
static constexpr float s_shapeMirrorWidth = 1.03f;		// wider than this part of its width is a mirror
static constexpr float s_shapeRoofTolerance = 0.03f;
static constexpr float s_shapeCabinStepZ = 0.05f;		// the cells of the side view the cabin is found in
static constexpr float s_shapeCabinBase = 0.04f;		// the cabin starts above the body and goes into it by this height
static constexpr float s_shapeMirrorLength = 0.5f;		// along the car
static constexpr float s_shapeMinBend = 0.08f;			// the depth of the side view at the bottom of a window

bool EGFManBuildHull(ArrayCRef<maVec3> points, Array<int>& outIndices)
{
	outIndices.clear();
	if (points.numElem() < 4)
		return false;

	btConvexHullComputer hull;
	hull.compute(&points[0].x, sizeof(maVec3), points.numElem(), 0.0f, 0.0f);

	const maVec3 origin = points[0];
	float volume = 0.0f;
	for (int i = 0; i < hull.faces.size(); ++i)
	{
		const btConvexHullComputer::Edge* firstEdge = &hull.edges[hull.faces[i]];
		const int first = firstEdge->getSourceVertex();
		for (const btConvexHullComputer::Edge* edge = firstEdge->getNextEdgeOfFace(); edge->getTargetVertex() != first; edge = edge->getNextEdgeOfFace())
		{
			const int triangle[3] = {
				hull.original_vertex_index[first],
				hull.original_vertex_index[edge->getSourceVertex()],
				hull.original_vertex_index[edge->getTargetVertex()]
			};
			for (const int index : triangle)
				outIndices.append(index);
			volume += maDot(points[triangle[0]] - origin, maCross(points[triangle[1]] - origin, points[triangle[2]] - origin)) / 6.0f;
		}
	}

	if (maAbs(volume) < s_shapeMinVolume)
	{
		outIndices.clear();
		return false;
	}

	if (volume < 0.0f)
	{
		for (int i = 0; i < outIndices.numElem(); i += 3)
			QuickSwap(outIndices[i + 1], outIndices[i + 2]);
	}
	return true;
}

bool EGFManBuildHullPoints(Array<maVec3>& points, Array<int>& outIndices)
{
	return EGFManBuildHull(points, outIndices) && EGFManRemoveUnusedPoints(points, outIndices);
}

bool EGFManRemoveUnusedPoints(Array<maVec3>& points, Array<int>& indices)
{
	Array<int> remap(PP_SL);
	remap.setNum(points.numElem());
	for (int& index : remap)
		index = -1;

	Array<maVec3> usedPoints(PP_SL);
	for (int& index : indices)
	{
		if (remap[index] == -1)
			remap[index] = usedPoints.append(points[index]);
		index = remap[index];
	}
	points.swap(usedPoints);
	return indices.numElem() > 0;
}

void EGFManWeldPoints(ArrayCRef<maVec3> vertices, ArrayCRef<int> indices, Array<maVec3>& points, Array<int>& outIndices)
{
	points.clear();
	outIndices.clear();
	for (int i = 0; i + 2 < indices.numElem(); i += 3)
	{
		int triangle[3];
		for (int j = 0; j < 3; ++j)
			triangle[j] = points.addUnique(vertices[indices[i + j]], [](const maVec3& a, const maVec3& b) { return maDistance(a, b) < 0.0001f; });

		if (triangle[0] == triangle[1] || triangle[1] == triangle[2] || triangle[2] == triangle[0])
			continue;
		for (const int index : triangle)
			outIndices.append(index);
	}
}

void EGFManMakeMeshShape(ArrayCRef<maVec3> model, int maxTriangles, Array<maVec3>& points, Array<int>& outIndices)
{
	points.clear();
	outIndices.clear();
	if (model.isEmpty())
		return;

	const int numVertices = model.numElem();
	Array<uint> remap(PP_SL);
	remap.setNum(numVertices);
	const int numUnique = static_cast<int>(meshopt_generateVertexRemap(remap.ptr(), nullptr, numVertices, model.ptr(), numVertices, sizeof(maVec3)));

	Array<maVec3> unique(PP_SL);
	unique.setNum(numUnique);
	meshopt_remapVertexBuffer(unique.ptr(), model.ptr(), numVertices, sizeof(maVec3), remap.ptr());

	Array<uint> simplified(PP_SL);
	simplified.setNum(numVertices);
	int numIndices = static_cast<int>(meshopt_simplify(simplified.ptr(), remap.ptr(), numVertices, &unique[0].x, numUnique, sizeof(maVec3), maxTriangles * 3, 1.0f, 0, nullptr));

	// a model of many separate parts keeps the edges of all of them
	if (numIndices > maxTriangles * 3)
		numIndices = static_cast<int>(meshopt_simplifySloppy(simplified.ptr(), remap.ptr(), numVertices, &unique[0].x, numUnique, sizeof(maVec3), maxTriangles * 3, 1.0f, nullptr));

	Array<int> indices(PP_SL);
	for (int i = 0; i < numIndices; ++i)
		indices.append(static_cast<int>(simplified[i]));
	EGFManWeldPoints(unique, indices, points, outIndices);
}

//-------------------------------------------------------------------------------------------------

static maBox shapeGetBounds(ArrayCRef<maVec3> points)
{
	maBox bounds;
	for (const maVec3& point : points)
		bounds.AddVertex(point);
	return bounds;
}

// the points of the triangles not farther from each other than the sample step
template<typename F>
static void shapeForEachSample(ArrayCRef<maVec3> model, F func)
{
	for (int i = 0; i + 2 < model.numElem(); i += 3)
	{
		const maVec3 edgeA = model[i + 1] - model[i];
		const maVec3 edgeB = model[i + 2] - model[i];
		const float maxLength = maMax(maLength(edgeA), maMax(maLength(edgeB), maLength(edgeB - edgeA)));
		const int steps = maClamp(static_cast<int>(maxLength / s_shapeSampleStep) + 1, 1, 256);
		for (int a = 0; a <= steps; ++a)
		{
			for (int b = 0; a + b <= steps; ++b)
				func(model[i] + edgeA * (static_cast<float>(a) / steps) + edgeB * (static_cast<float>(b) / steps));
		}
	}
}

// drops the inner points of the convex line while they are closer to it than the tolerance
static void shapeSimplifyLine(Array<maVec2>& line, float tolerance)
{
	while (line.numElem() > 2)
	{
		int closest = -1;
		float closestDist = tolerance;
		for (int i = 1; i < line.numElem() - 1; ++i)
		{
			const float dist = maDistancePointSeg2D(line[i], line[i - 1], line[i + 1]);
			if (dist < closestDist)
			{
				closestDist = dist;
				closest = i;
			}
		}
		if (closest == -1)
			break;
		line.removeIndex(closest);
	}
}

// the hull line of (along, across) points on the positive or the negative side of across, along grows
static void shapeHullLine(ArrayCRef<maVec2> linePoints, bool positive, Array<maVec2>& line)
{
	Array<maVec2> points(PP_SL);
	points.append(linePoints.ptr(), linePoints.numElem());

	// closed to a level the line can't reach, the hull has nothing else on that side
	float farLevel = 0.0f;
	maVec2 range(F_INFINITY, -F_INFINITY);
	for (const maVec2& point : points)
	{
		farLevel = positive ? maMin(farLevel, point.y) : maMax(farLevel, point.y);
		range.x = maMin(range.x, point.x);
		range.y = maMax(range.y, point.x);
	}
	farLevel += positive ? -1.0f : 1.0f;
	points.append(maVec2(range.x, farLevel));
	points.append(maVec2(range.y, farLevel));

	Array<maVec2> hull(PP_SL);
	maConvexHull2D(points, hull);

	line.clear();
	for (const maVec2& point : hull)
	{
		if (point.y != farLevel)
			line.append(point);
	}
	arraySort(line, [](const maVec2& a, const maVec2& b) { return sortCompare(a.x, b.x); });
}

static float shapeLineValue(ArrayCRef<maVec2> line, float along)
{
	if (line.isEmpty())
		return 0.0f;
	if (along <= line[0].x)
		return line[0].y;
	for (int i = 1; i < line.numElem(); ++i)
	{
		if (along > line[i].x)
			continue;
		const float length = line[i].x - line[i - 1].x;
		return length > F_EPS ? maLerp(line[i - 1].y, line[i].y, (along - line[i - 1].x) / length) : line[i].y;
	}
	return line[line.numElem() - 1].y;
}

float EGFManBodyOutline::GetHalfWidth(float z) const
{
	return shapeLineValue(side, z);
}

void EGFManMakeOutlineSide(ArrayCRef<maVec2> points, float tolerance, EGFManBodyOutline& outline)
{
	outline.side.clear();
	if (points.isEmpty())
		return;
	shapeHullLine(points, true, outline.side);
	shapeSimplifyLine(outline.side, tolerance);
}

// the outline of the model between the heights in the top view
static void shapeMakeOutline(ArrayCRef<maVec3> model, float minY, float maxY, float tolerance, EGFManBodyOutline& outline)
{
	// the corners of the triangles cut by the heights, the widest places are in them
	Array<maVec2> points(PP_SL);
	for (int i = 0; i < model.numElem(); ++i)
	{
		const maVec3& from = model[i];
		if (from.y >= minY && from.y <= maxY)
			points.append(maVec2(from.z, maAbs(from.x)));

		const maVec3& to = model[i % 3 == 2 ? i - 2 : i + 1];
		for (const float level : { minY, maxY })
		{
			if ((from.y < level) == (to.y < level))
				continue;
			const maVec3 cut = maLerp(from, to, (level - from.y) / (to.y - from.y));
			points.append(maVec2(cut.z, maAbs(cut.x)));
		}
	}

	EGFManMakeOutlineSide(points, tolerance, outline);
}

void EGFManMakeBodyOutline(ArrayCRef<maVec3> model, const EGFManCarShapeParams& params, EGFManBodyOutline& outline)
{
	const maBox bounds = shapeGetBounds(model);
	shapeMakeOutline(model, bounds.minPoint.y, maLerp(bounds.minPoint.y, bounds.maxPoint.y, params.bodyTop), params.tolerance, outline);
}

//-------------------------------------------------------------------------------------------------

void EGFManMakeBoxShape(ArrayCRef<maVec3> model, Array<maVec3>& points)
{
	points.clear();
	if (model.isEmpty())
		return;

	const maBox bounds = shapeGetBounds(model);
	for (int i = 0; i < 8; ++i)
		points.append(bounds.GetVertex(i));
}

// on both sides of the middle plane, once when it is on the plane
static void shapeAddMirrored(Array<maVec3>& points, const maVec3& point)
{
	const float halfWidth = maAbs(point.x);
	if (halfWidth < 0.001f)
	{
		points.addUnique(maVec3(0.0f, point.y, point.z));
		return;
	}
	points.addUnique(maVec3(halfWidth, point.y, point.z));
	points.addUnique(maVec3(-halfWidth, point.y, point.z));
}

void EGFManMakeHullShape(ArrayCRef<maVec3> model, int maxPoints, bool symmetric, Array<maVec3>& points)
{
	// only the hull vertices of the model can be the farthest ones
	Array<maVec3> candidates(PP_SL);
	candidates.append(model.ptr(), model.numElem());
	if (symmetric)
	{
		for (const maVec3& point : model)
			candidates.append(maVec3(-point.x, point.y, point.z));
	}

	points.clear();
	Array<int> indices(PP_SL);
	if (!EGFManBuildHullPoints(candidates, indices) || candidates.numElem() <= maxPoints)
	{
		points.swap(candidates);
		return;
	}

	auto addPoint = [&](const maVec3& point) {
		if (symmetric)
			shapeAddMirrored(points, point);
		else
			points.addUnique(point);
	};

	// the corners give the first volume; of the box scaled to a cube, a low and long model has its
	// bottom in all of them otherwise
	const maVec3 size = shapeGetBounds(candidates).GetSize();
	for (int i = 0; i < 8; ++i)
	{
		const maVec3 dir = maVec3(i & 1 ? 1.0f : -1.0f, i & 2 ? 1.0f : -1.0f, i & 4 ? 1.0f : -1.0f) / size;
		int farthest = 0;
		for (int j = 1; j < candidates.numElem(); ++j)
		{
			if (maDot(candidates[j], dir) > maDot(candidates[farthest], dir))
				farthest = j;
		}
		addPoint(candidates[farthest]);
	}

	const int pointsPerStep = symmetric ? 2 : 1;
	while (points.numElem() + pointsPerStep <= maxPoints && EGFManBuildHull(points, indices))
	{
		int farthest = -1;
		float farthestDist = 0.001f;
		for (int j = 0; j < candidates.numElem(); ++j)
		{
			float dist = -F_INFINITY;
			for (int i = 0; i < indices.numElem(); i += 3)
			{
				const maVec3& a = points[indices[i]];
				const maVec3 normal = maCross(points[indices[i + 1]] - a, points[indices[i + 2]] - a);
				const float length = maLength(normal);
				if (length > 1e-8f)
					dist = maMax(dist, maDot(normal, candidates[j] - a) / length);
			}
			if (dist > farthestDist)
			{
				farthestDist = dist;
				farthest = j;
			}
		}
		if (farthest == -1)
			break;

		// the hull leaves out nearly flat points, one of them must not be taken forever
		addPoint(candidates[farthest]);
		candidates.removeIndex(farthest);
	}
	EGFManBuildHullPoints(points, indices);
}

// the top of the body sides along the model: (z, y) of the highest cell as wide as the body there
static void shapeGetSideTops(ArrayCRef<maVec3> model, const maBox& bounds, float bodyTop, Array<maVec2>& points)
{
	const maVec3 size = bounds.GetSize();
	const int numY = static_cast<int>(size.y / s_shapeProfileStepY) + 1;
	const int numZ = static_cast<int>(size.z / s_shapeProfileStepZ) + 1;
	Array<float> halfWidths(PP_SL);
	halfWidths.setNum(numY * numZ);
	for (float& halfWidth : halfWidths)
		halfWidth = 0.0f;

	shapeForEachSample(model, [&](const maVec3& p) {
		const int y = maClamp(static_cast<int>((p.y - bounds.minPoint.y) / s_shapeProfileStepY), 0, numY - 1);
		const int z = maClamp(static_cast<int>((p.z - bounds.minPoint.z) / s_shapeProfileStepZ), 0, numZ - 1);
		float& halfWidth = halfWidths[z * numY + y];
		halfWidth = maMax(halfWidth, maAbs(p.x));
	});

	const int bandTop = maClamp(static_cast<int>(size.y * bodyTop / s_shapeProfileStepY), 0, numY - 1);
	for (int z = 0; z < numZ; ++z)
	{
		const float* column = &halfWidths[z * numY];
		float bodyWidth = 0.0f;
		for (int y = 0; y <= bandTop; ++y)
			bodyWidth = maMax(bodyWidth, column[y]);
		if (bodyWidth <= 0.0f)
			continue;

		// gaps of the panels are not the end of the side
		int top = 0;
		int gap = 0;
		for (int y = 0; y < numY; ++y)
		{
			if (y > bandTop && column[y] > bodyWidth * s_shapeMirrorWidth)
				break;
			if (column[y] >= bodyWidth * s_shapeSideWidth)
			{
				top = y;
				gap = 0;
			}
			else if (y > bandTop && ++gap > 3)
				break;
		}
		points.append(maVec2(bounds.minPoint.z + (z + 0.5f) * s_shapeProfileStepZ, bounds.minPoint.y + (top + 1) * s_shapeProfileStepY));
	}
}

// vertical walls: the points of the outline and of the bends of the (z, y) line
static void shapeAddWalls(const EGFManBodyOutline& outline, ArrayCRef<maVec2> line, Array<maVec3>& points)
{
	for (const maVec2& sidePoint : outline.side)
		shapeAddMirrored(points, maVec3(sidePoint.y, shapeLineValue(line, sidePoint.x), sidePoint.x));
	for (const maVec2& bend : line)
		shapeAddMirrored(points, maVec3(outline.GetHalfWidth(bend.x), bend.y, bend.x));
}

void EGFManMakeCarShape(ArrayCRef<maVec3> model, const EGFManCarShapeParams& params, Array<maVec3>& points)
{
	points.clear();
	if (model.isEmpty())
		return;

	const maBox bounds = shapeGetBounds(model);
	const float height = bounds.GetSize().y;

	EGFManBodyOutline outline;
	EGFManMakeBodyOutline(model, params, outline);

	// (z, y) lines of the side view: the bottom, the top of the sides and the top of the model
	Array<maVec2> sideView(PP_SL);
	for (const maVec3& point : model)
		sideView.append(maVec2(point.z, point.y));

	Array<maVec2> bottomLine(PP_SL);
	Array<maVec2> sideTopLine(PP_SL);
	Array<maVec2> topLine(PP_SL);
	shapeHullLine(sideView, true, topLine);
	shapeHullLine(sideView, false, bottomLine);
	Array<maVec2> sideTops(PP_SL);
	shapeGetSideTops(model, bounds, params.bodyTop, sideTops);
	if (sideTops.numElem() > 1)
		shapeHullLine(sideTops, true, sideTopLine);
	if (outline.side.isEmpty() || sideTopLine.isEmpty())
	{
		EGFManMakeBoxShape(model, points);
		return;
	}
	shapeSimplifyLine(bottomLine, params.tolerance);
	shapeSimplifyLine(sideTopLine, params.tolerance);

	shapeAddWalls(outline, bottomLine, points);
	shapeAddWalls(outline, sideTopLine, points);

	// the roof: its edge and its top
	const float roofLevels[] = { 0.1f, 0.03f };
	for (const float level : roofLevels)
	{
		const float ringY = bounds.maxPoint.y - height * level;
		EGFManBodyOutline ring;
		shapeMakeOutline(model, ringY, bounds.maxPoint.y, s_shapeRoofTolerance, ring);
		for (const maVec2& ringPoint : ring.side)
		{
			const float topY = shapeLineValue(topLine, ringPoint.x);
			shapeAddMirrored(points, maVec3(ringPoint.y, level == roofLevels[0] ? maMin(ringY, topY) : topY, ringPoint.x));
		}
	}

	Array<int> indices(PP_SL);
	EGFManBuildHullPoints(points, indices);
}

//-------------------------------------------------------------------------------------------------
// The body and the cabin

// The widths of the model in (height, length) cells of the side view: of everything at this height
// and above it, so the windows are not empty. What is short along the car is cut: the mirrors, the
// antennas, the sign of a taxi.
struct ShapeSideCells
{
	Array<float>	halfWidths{ PP_SL };	// -1 when the cell is empty
	maVec3			origin{ 0.0f };
	int				numY{ 0 };
	int				numZ{ 0 };

	int GetY(float y) const { return maClamp(static_cast<int>((y - origin.y) / s_shapeProfileStepY), 0, numY - 1); }
	int GetZ(float z) const { return maClamp(static_cast<int>((z - origin.z) / s_shapeCabinStepZ), 0, numZ - 1); }
	float GetCenterZ(int z) const { return origin.z + (z + 0.5f) * s_shapeCabinStepZ; }

	void Make(ArrayCRef<maVec3> model, const maBox& bounds)
	{
		origin = bounds.minPoint;
		numY = static_cast<int>(bounds.GetSize().y / s_shapeProfileStepY) + 1;
		numZ = static_cast<int>(bounds.GetSize().z / s_shapeCabinStepZ) + 1;
		halfWidths.setNum(numY * numZ);
		for (float& halfWidth : halfWidths)
			halfWidth = -1.0f;
		shapeForEachSample(model, [&](const maVec3& p) {
			float& halfWidth = halfWidths[GetZ(p.z) * numY + GetY(p.y)];
			halfWidth = maMax(halfWidth, maAbs(p.x));
		});
		for (int z = 0; z < numZ; ++z)
		{
			for (int y = numY - 2; y >= 0; --y)
				halfWidths[z * numY + y] = maMax(halfWidths[z * numY + y], halfWidths[z * numY + y + 1]);
		}

		// every cell gets the widest of the lengths it is in
		const int length = maMin(static_cast<int>(s_shapeMirrorLength / s_shapeCabinStepZ) + 1, numZ);
		Array<float> row(PP_SL);
		row.setNum(numZ);
		for (int y = 0; y < numY; ++y)
		{
			for (float& halfWidth : row)
				halfWidth = -1.0f;
			for (int start = 0; start + length <= numZ; ++start)
			{
				float narrowest = F_INFINITY;
				for (int z = start; z < start + length; ++z)
					narrowest = maMin(narrowest, halfWidths[z * numY + y]);
				for (int z = start; z < start + length; ++z)
					row[z] = maMax(row[z], narrowest);
			}
			for (int z = 0; z < numZ; ++z)
				halfWidths[z * numY + y] = row[z];
		}
	}
};

// the lowest place of the (z, y) profile under the straight line from the end of the car to its roof,
// -1 when the profile goes to the roof without a bend
static int shapeFindWindowBend(ArrayCRef<maVec2> profile, int endIdx, int roofIdx)
{
	const maVec2 dir = maNormalize(profile[roofIdx] - profile[endIdx]);
	const int step = roofIdx > endIdx ? 1 : -1;
	int bendIdx = -1;
	float bendDepth = s_shapeMinBend;
	for (int i = endIdx + step; i != roofIdx; i += step)
	{
		const maVec2 offset = profile[i] - profile[endIdx];
		const float depth = (dir.x * offset.y - dir.y * offset.x) * -step;
		if (depth > bendDepth)
		{
			bendDepth = depth;
			bendIdx = i;
		}
	}
	return bendIdx;
}

bool EGFManMakeCarBodyCabin(ArrayCRef<maVec3> model, const EGFManCarShapeParams& params, int cabinPoints, Array<maVec3>& bodyPoints, Array<maVec3>& cabinHull)
{
	bodyPoints.clear();
	cabinHull.clear();
	if (model.isEmpty())
		return false;

	const maBox bounds = shapeGetBounds(model);

	EGFManBodyOutline outline;
	EGFManMakeBodyOutline(model, params, outline);

	ShapeSideCells cells;
	cells.Make(model, bounds);

	// the side view from the rear to the front: (z, y) of the top
	Array<maVec2> profile(PP_SL);
	for (int z = 0; z < cells.numZ; ++z)
	{
		int top = cells.numY - 1;
		while (top > 0 && cells.halfWidths[z * cells.numY + top] < 0.0f)
			--top;
		profile.append(maVec2(cells.GetCenterZ(z), bounds.minPoint.y + (top + 1) * s_shapeProfileStepY));
	}

	float roofY = bounds.minPoint.y;
	for (const maVec2& top : profile)
		roofY = maMax(roofY, top.y);
	roofY -= (roofY - bounds.minPoint.y) * 0.1f;
	int roofRear = 0;
	while (profile[roofRear].y < roofY)
		++roofRear;
	int roofFront = profile.numElem() - 1;
	while (profile[roofFront].y < roofY)
		--roofFront;

	const int rearBend = shapeFindWindowBend(profile, 0, roofRear);
	const int frontBend = shapeFindWindowBend(profile, profile.numElem() - 1, roofFront);
	if (outline.side.isEmpty() || (rearBend == -1 && frontBend == -1))
		return false;

	// the line where the cabin stands on the body
	Array<maVec2> baseLine(PP_SL);
	if (rearBend != -1)
		baseLine.append(profile[rearBend]);
	if (frontBend != -1)
		baseLine.append(profile[frontBend]);
	const float cabinRear = rearBend != -1 ? profile[rearBend].x : bounds.minPoint.z;
	const float cabinFront = frontBend != -1 ? profile[frontBend].x : bounds.maxPoint.z;

	// the body: the walls as of the whole car, their top does not go up the cabin
	Array<maVec2> sideView(PP_SL);
	for (const maVec3& point : model)
		sideView.append(maVec2(point.z, point.y));
	Array<maVec2> bottomLine(PP_SL);
	shapeHullLine(sideView, false, bottomLine);
	shapeSimplifyLine(bottomLine, params.tolerance);

	Array<maVec2> sideTops(PP_SL);
	Array<maVec2> sideTopLine(PP_SL);
	shapeGetSideTops(model, bounds, params.bodyTop, sideTops);
	for (maVec2& top : sideTops)
	{
		if (top.x > cabinRear && top.x < cabinFront)
			top.y = maMin(top.y, shapeLineValue(baseLine, top.x));
	}
	if (sideTops.numElem() < 2)
		return false;
	shapeHullLine(sideTops, true, sideTopLine);
	shapeSimplifyLine(sideTopLine, params.tolerance);
	shapeAddWalls(outline, bottomLine, bodyPoints);
	shapeAddWalls(outline, sideTopLine, bodyPoints);

	// the middle of the hood and of the trunk is higher than the sides
	Array<maVec2> deck(PP_SL);
	Array<maVec2> deckLine(PP_SL);
	for (const maVec2& top : profile)
	{
		if ((rearBend != -1 && top.x <= cabinRear) || (frontBend != -1 && top.x >= cabinFront))
			deck.append(top);
	}
	shapeHullLine(deck, true, deckLine);
	shapeSimplifyLine(deckLine, params.tolerance);
	for (const maVec2& top : deckLine)
	{
		const int z = cells.GetZ(top.x);
		const float halfWidth = cells.halfWidths[z * cells.numY + maMax(cells.GetY(top.y - s_shapeProfileStepY * 0.5f) - 1, 0)];
		shapeAddMirrored(bodyPoints, maVec3(maMin(halfWidth, outline.GetHalfWidth(top.x)), top.y, top.x));
	}

	// the cabin: what is above the body between the bends
	Array<maVec3> cabin(PP_SL);
	shapeForEachSample(model, [&](const maVec3& p) {
		if (p.z < cabinRear || p.z > cabinFront || p.y < shapeLineValue(baseLine, p.z) + s_shapeCabinBase)
			return;

		// the very top of the roof is short too, it is as wide as a little below
		const int y = maMax(cells.GetY(p.y) - 2, 0);
		if (maAbs(p.x) <= cells.halfWidths[cells.GetZ(p.z) * cells.numY + y] + 0.02f)
			cabin.append(p);
	});
	EGFManMakeHullShape(cabin, cabinPoints, true, cabinHull);

	// the bottom goes straight down into the body
	const int numCabinPoints = cabinHull.numElem();
	for (int i = 0; i < numCabinPoints; ++i)
	{
		const maVec3 point = cabinHull[i];
		const float baseY = shapeLineValue(baseLine, point.z);
		if (point.y < baseY + s_shapeCabinBase * 2.0f)
			cabinHull.append(maVec3(point.x, baseY - s_shapeCabinBase, point.z));
	}

	Array<int> indices(PP_SL);
	return EGFManBuildHullPoints(bodyPoints, indices) && EGFManBuildHullPoints(cabinHull, indices);
}

void EGFManMakeSection(ArrayCRef<maVec3> triangles, int axis, float position, Array<maVec3>& lines)
{
	maVec3 normal(vec3_zero);
	normal[axis] = 1.0f;
	const maPlane plane(normal, -position);

	for (int i = 0; i + 2 < triangles.numElem(); i += 3)
	{
		FixedArray<maVec3, 2> segment;
		if (!maPlaneTriangleIntersection(plane, &triangles[i], segment))
			continue;
		lines.append(segment[0]);
		lines.append(segment[1]);
	}
}

//-------------------------------------------------------------------------------------------------

// the model properties (usage, comments) of the file that is rewritten, the loaded data has no comments
static physmodelprops_t shapeReadPhysProps(const char* fileName)
{
	physmodelprops_t props;
	props.usageType = PHYSMODEL_USAGE_RIGID_COMP;

	IFileStreamPtr file = g_fileSystem->Open(fileName, FS_OPEN_READ, SP_MOD);
	lumpfilehdr_t header;
	if (!file || !file->Read(&header, 1, sizeof(header)) || header.ident != PHYSFILE_ID)
		return props;

	for (int i = 0; i < header.numLumps; ++i)
	{
		lumpfilelump_t lump;
		if (!file->Read(&lump, 1, sizeof(lump)))
			break;
		if (lump.type == PHYSFILE_PROPERTIES && lump.size == sizeof(props))
		{
			file->Read(&props, 1, sizeof(props));
			break;
		}
		file->Seek(lump.size, FS_SEEK_CUR);
	}
	return props;
}

bool EGFManSavePhysShape(const char* fileName, const StudioPhysData& physData, int objectIdx, EPhysShapeType shapeType, ArrayCRef<EGFManShapePart> parts)
{
	const physmodelprops_t props = shapeReadPhysProps(fileName);

	maBox partsBounds;
	for (const EGFManShapePart& part : parts)
		partsBounds.Merge(shapeGetBounds(part.points));

	Array<physgeominfo_t> shapes(PP_SL);
	Array<maVec3> fileVertices(PP_SL);
	Array<int> fileIndices(PP_SL);

	auto addShape = [&](EPhysShapeType type, ArrayCRef<maVec3> shapeVertices, ArrayCRef<int> shapeIndices) {
		physgeominfo_t shape;
		shape.type = type;
		shape.startIndices = fileIndices.numElem();
		shape.numIndices = shapeIndices.numElem();

		// the vertices the shape uses, in the order of its indices
		Array<int> remap(PP_SL);
		remap.setNum(shapeVertices.numElem());
		for (int& index : remap)
			index = -1;
		for (const int index : shapeIndices)
		{
			if (remap[index] == -1)
				remap[index] = fileVertices.append(shapeVertices[index]);
			fileIndices.append(remap[index]);
		}
		return shapes.append(shape);
	};

	auto addParts = [&](physobject_t& object) {
		memset(object.shapeIndex, -1, sizeof(object.shapeIndex));
		object.numShapes = 0;
		for (const EGFManShapePart& part : parts)
		{
			if (object.numShapes < MAX_PHYS_GEOM_PER_OBJECT)
				object.shapeIndex[object.numShapes++] = addShape(shapeType, part.points, part.indices);
		}
	};

	Array<int> shapeRemap(PP_SL);
	shapeRemap.setNum(physData.shapes.numElem());
	for (int& index : shapeRemap)
		index = -1;

	Array<PhyNamedObject> objects(PP_SL);
	for (int i = 0; i < physData.objects.numElem(); ++i)
	{
		const StudioPhyObjData& objData = physData.objects[i];
		PhyNamedObject& object = objects.append();
		CString::PrintF(object.name, sizeof(object.name), "%s", objData.name.ToCString());
		object.object = objData.desc;

		maBox oldBounds;
		for (int j = 0; j < objData.desc.numShapes; ++j)
		{
			const int shapeIdx = objData.desc.shapeIndex[j];
			const physgeominfo_t& desc = physData.shapes[shapeIdx].desc;
			const ArrayCRef<int> shapeIndices(physData.indices.ptr() + desc.startIndices, desc.numIndices);
			if (i == objectIdx)
			{
				for (const int index : shapeIndices)
					oldBounds.AddVertex(physData.vertices[index]);
				continue;
			}
			if (shapeRemap[shapeIdx] == -1)
				shapeRemap[shapeIdx] = addShape(static_cast<EPhysShapeType>(desc.type), physData.vertices, shapeIndices);
			object.object.shapeIndex[j] = shapeRemap[shapeIdx];
		}
		if (i != objectIdx)
			continue;

		addParts(object.object);
		if (maDistance(object.object.massCenter, oldBounds.GetCenter()) < 0.001f)
			object.object.massCenter = partsBounds.GetCenter();
	}

	if (objects.isEmpty())
	{
		PhyNamedObject& object = objects.append();
		CString::PrintF(object.name, sizeof(object.name), "obj_0");
		CString::PrintF(object.object.surfaceprops, sizeof(object.object.surfaceprops), "default");
		addParts(object.object);
		object.object.massCenter = partsBounds.GetCenter();
	}

	IFileStreamPtr file = g_fileSystem->Open(fileName, FS_OPEN_WRITE, SP_MOD);
	if (!file)
	{
		MsgError("Can't write '%s'\n", fileName);
		return false;
	}

	EGFWritePhysModel(file, props, shapes, objects, physData.joints, fileVertices, fileIndices);
	MsgInfo("Saved %s\n", fileName);
	return true;
}
