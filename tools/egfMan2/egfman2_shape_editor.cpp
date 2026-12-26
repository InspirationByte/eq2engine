//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - editor of a collision shape over the model
//////////////////////////////////////////////////////////////////////////////////

#include <imgui.h>

#include "core/core_common.h"
#include "math/Utility.h"
#include "imgui_backend/imgui_points.h"
#include "input/in_keys_ident.h"
#include "render/IDebugOverlay.h"
#include "egfman2_overlay.h"
#include "egfman2_shape_editor.h"

static constexpr float s_shapeSideEps = 0.005f;			// closer to the middle plane is on it
static constexpr float s_shapeMirrorDist = 0.02f;		// how far the point of the other side may be
static constexpr float s_shapePickDist = 10.0f;			// pixels at the scale 1
static constexpr float s_shapePointRadius = 4.0f;		// smaller than IMGUI_POINT_RADIUS, the points of a shape are close
static constexpr float s_shapeClickDist = 3.0f;			// a shorter drag of the box is a click

static const maVec3 s_shapePartColors[] = { maVec3(0.1f, 0.8f, 0.7f), maVec3(0.25f, 0.45f, 1.0f), maVec3(0.75f, 0.35f, 0.9f) };
static const ColorRGBA s_shapeEdgeColor(0.2f, 1.0f, 0.9f, 1.0f);
static const ColorRGBA s_shapeOpenEdgeColor(1.0f, 0.3f, 0.2f, 1.0f);
static const ColorRGBA s_shapeModelSectionColor(1.0f, 0.85f, 0.1f, 1.0f);
static const ColorRGBA s_shapeSectionColor(1.0f, 0.2f, 0.9f, 1.0f);

CEGFManShapeEditor::CEGFManShapeEditor()
{
	m_gizmo.SetDragHandlers([this](int axes) {
		m_dragPoints = m_shape.points;
		GetEditedPoints(m_dragIdxs);
		m_dragSide = m_gizmo.m_transform.t.x < -s_shapeSideEps ? -1.0f : 1.0f;
		return m_dragIdxs.numElem() > 0;
	}, [this](const maVec3& movement) {
		MoveSelection(movement);
	}, nullptr, [this](bool cancel) {
		if (cancel)
		{
			m_shape.points = m_dragPoints;
			PointsChanged();
			return;
		}
		Commit();
	});
}

void CEGFManShapeEditor::Open(ArrayCRef<EGFManShapePart> parts, bool concave)
{
	Close();

	m_shape.concave = concave;
	m_symmetry = !concave;
	SetParts(parts);

	PointsChanged();
	m_history.append(m_shape);
	m_open = true;
}

void CEGFManShapeEditor::SetParts(ArrayCRef<EGFManShapePart> parts)
{
	m_gizmo.Cancel();
	m_selection.clear();
	m_shape.points.clear();
	m_shape.parts.clear();
	m_shape.indices.clear();
	for (int i = 0; i < parts.numElem(); ++i)
	{
		const int startPoint = m_shape.points.numElem();
		for (const maVec3& point : parts[i].points)
		{
			m_shape.points.append(point);
			m_shape.parts.append(i);
		}
		for (const int index : parts[i].indices)
			m_shape.indices.append(startPoint + index);
	}
}

int CEGFManShapeEditor::GetNumParts() const
{
	int numParts = 0;
	for (const int part : m_shape.parts)
		numParts = maMax(numParts, part + 1);
	return numParts;
}

void CEGFManShapeEditor::Close()
{
	m_open = false;
	m_gizmo.Cancel();
	m_shape.points.clear();
	m_shape.parts.clear();
	m_shape.indices.clear();
	m_shape.concave = false;
	m_edges.clear();
	m_selection.clear();
	m_history.clear();
	m_historyPos = 0;
	m_boxSelect = false;
	m_edited = false;
}

bool CEGFManShapeEditor::GetShape(Array<EGFManShapePart>& parts) const
{
	const int numParts = GetNumParts();
	for (int i = 0; i < numParts; ++i)
	{
		EGFManShapePart part;
		part.points = m_shape.points;
		for (const int index : m_shape.indices)
		{
			if (m_shape.parts[index] == i)
				part.indices.append(index);
		}
		if (EGFManRemoveUnusedPoints(part.points, part.indices))
			parts.append(part);
	}
	return parts.numElem() > 0;
}

bool CEGFManShapeEditor::PopEdited()
{
	const bool edited = m_edited;
	m_edited = false;
	return edited;
}

void CEGFManShapeEditor::PointsChanged()
{
	const Array<maVec3>& points = m_shape.points;
	const Array<int>& indices = m_shape.indices;
	if (!m_shape.concave)
	{
		m_shape.indices.clear();
		const int numParts = GetNumParts();
		for (int i = 0; i < numParts; ++i)
		{
			Array<maVec3> partPoints(PP_SL);
			Array<int> pointIdxs(PP_SL);
			for (int j = 0; j < points.numElem(); ++j)
			{
				if (m_shape.parts[j] != i)
					continue;
				partPoints.append(points[j]);
				pointIdxs.append(j);
			}
			Array<int> hull(PP_SL);
			EGFManBuildHull(partPoints, hull);
			for (const int index : hull)
				m_shape.indices.append(pointIdxs[index]);
		}
	}

	// the triangles with the same edge go one after another
	struct TriEdge
	{
		int	from;
		int	to;
	};
	Array<TriEdge> triEdges(PP_SL);
	for (int i = 0; i < indices.numElem(); ++i)
	{
		const int a = indices[i];
		const int b = indices[i - i % 3 + (i + 1) % 3];
		triEdges.append({ maMin(a, b), maMax(a, b) });
	}
	arraySort(triEdges, [](const TriEdge& a, const TriEdge& b) {
		return a.from == b.from ? a.to - b.to : a.from - b.from;
	});

	m_edges.clear();
	for (int i = 0; i < triEdges.numElem(); )
	{
		const TriEdge& edge = triEdges[i];
		int next = i + 1;
		while (next < triEdges.numElem() && triEdges[next].from == edge.from && triEdges[next].to == edge.to)
			++next;

		m_edges.append({ edge.from, edge.to, next - i == 1 });
		i = next;
	}
}

void CEGFManShapeEditor::Commit()
{
	const Shape& shown = m_history[m_historyPos];
	if (shown.concave == m_shape.concave
		&& shown.points.numElem() == m_shape.points.numElem() && !memcmp(shown.points.ptr(), m_shape.points.ptr(), m_shape.points.numElem() * sizeof(maVec3))
		&& !memcmp(shown.parts.ptr(), m_shape.parts.ptr(), m_shape.parts.numElem() * sizeof(int))
		&& (!m_shape.concave || (shown.indices.numElem() == m_shape.indices.numElem() && !memcmp(shown.indices.ptr(), m_shape.indices.ptr(), m_shape.indices.numElem() * sizeof(int)))))
		return;

	PointsChanged();
	m_history.setNum(m_historyPos + 1);
	m_historyPos = m_history.append(m_shape);
	m_edited = true;
}

void CEGFManShapeEditor::SetShape(const Shape& shape)
{
	// an edit that moves the points keeps the selection
	if (shape.points.numElem() != m_shape.points.numElem())
		m_selection.clear();
	m_shape = shape;
	PointsChanged();
}

void CEGFManShapeEditor::Undo()
{
	if (m_gizmo.IsDragging())
	{
		m_gizmo.Cancel();
		return;
	}
	if (m_historyPos == 0)
		return;
	SetShape(m_history[--m_historyPos]);
	m_edited = true;
}

void CEGFManShapeEditor::Redo()
{
	if (m_gizmo.IsDragging() || m_historyPos + 1 >= m_history.numElem())
		return;
	SetShape(m_history[++m_historyPos]);
	m_edited = true;
}

//-------------------------------------------------------------------------------------------------
// Edits

int CEGFManShapeEditor::FindMirrored(int pointIdx) const
{
	const maVec3 mirrored = m_shape.points[pointIdx] * maVec3(-1.0f, 1.0f, 1.0f);
	int closest = -1;
	float closestDist = s_shapeMirrorDist;
	for (int i = 0; i < m_shape.points.numElem(); ++i)
	{
		const float dist = maDistance(m_shape.points[i], mirrored);
		if (i != pointIdx && m_shape.parts[i] == m_shape.parts[pointIdx] && dist < closestDist)
		{
			closestDist = dist;
			closest = i;
		}
	}
	return closest;
}

void CEGFManShapeEditor::GetEditedPoints(Array<int>& pointIdxs) const
{
	pointIdxs = m_selection;
	if (!m_symmetry)
		return;

	for (const int pointIdx : m_selection)
	{
		if (maAbs(m_shape.points[pointIdx].x) < s_shapeSideEps)
			continue;
		const int mirroredIdx = FindMirrored(pointIdx);
		if (mirroredIdx != -1)
			pointIdxs.addUnique(mirroredIdx);
	}
}

maVec3 CEGFManShapeEditor::GetSelectionCenter() const
{
	maBox bounds;
	for (const int pointIdx : m_selection)
		bounds.AddVertex(m_shape.points[pointIdx]);
	return bounds.GetCenter();
}

void CEGFManShapeEditor::MoveSelection(const maVec3& movement)
{
	for (const int pointIdx : m_dragIdxs)
	{
		maVec3 pointMovement = movement;
		if (m_symmetry)
		{
			// the points of the middle plane stay on it, the sides move apart or together
			const float startX = m_dragPoints[pointIdx].x;
			pointMovement.x *= maAbs(startX) < s_shapeSideEps ? 0.0f : (startX * m_dragSide > 0.0f ? 1.0f : -1.0f);
		}
		m_shape.points[pointIdx] += pointMovement;
	}
	PointsChanged();
}

void CEGFManShapeEditor::FitWidth(ArrayCRef<maVec3> model)
{
	EGFManBodyOutline outline;
	EGFManMakeBodyOutline(model, m_carParams, outline);
	if (outline.side.isEmpty())
		return;

	Array<int> pointIdxs(PP_SL);
	GetEditedPoints(pointIdxs);
	for (const int pointIdx : pointIdxs)
	{
		maVec3& point = m_shape.points[pointIdx];
		if (maAbs(point.x) >= s_shapeSideEps)
			point.x = outline.GetHalfWidth(point.z) * (point.x > 0.0f ? 1.0f : -1.0f);
	}
	Commit();
}

void CEGFManShapeEditor::MakeVertical(bool byTop)
{
	Array<int> pointIdxs(PP_SL);
	GetEditedPoints(pointIdxs);

	maBox bounds;
	for (const int pointIdx : pointIdxs)
		bounds.AddVertex(m_shape.points[pointIdx]);
	const float middle = bounds.GetCenter().y;

	// the outline of the kept half, the points of the other one go onto it
	Array<maVec2> outline(PP_SL);
	for (const int pointIdx : pointIdxs)
	{
		const maVec3& point = m_shape.points[pointIdx];
		if ((point.y > middle) == byTop)
			outline.append(maVec2(point.z, maAbs(point.x)));
	}
	if (outline.isEmpty())
		return;

	EGFManBodyOutline sides;
	EGFManMakeOutlineSide(outline, 0.0f, sides);
	for (const int pointIdx : pointIdxs)
	{
		maVec3& point = m_shape.points[pointIdx];
		if ((point.y > middle) != byTop && maAbs(point.x) >= s_shapeSideEps)
			point.x = sides.GetHalfWidth(point.z) * (point.x > 0.0f ? 1.0f : -1.0f);
	}
	Commit();
}

void CEGFManShapeEditor::MirrorSide()
{
	Array<maVec3> points(PP_SL);
	Array<int> parts(PP_SL);
	auto addPoint = [&](const maVec3& point, int part) {
		points.append(point);
		parts.append(part);
	};
	for (int i = 0; i < m_shape.points.numElem(); ++i)
	{
		const maVec3& point = m_shape.points[i];
		if (point.x < -s_shapeSideEps)
			continue;
		if (point.x < s_shapeSideEps)
		{
			addPoint(maVec3(0.0f, point.y, point.z), m_shape.parts[i]);
			continue;
		}
		addPoint(point, m_shape.parts[i]);
		addPoint(point * maVec3(-1.0f, 1.0f, 1.0f), m_shape.parts[i]);
	}

	m_selection.clear();
	m_shape.points = points;
	m_shape.parts = parts;
	Commit();
}

void CEGFManShapeEditor::AddPoint()
{
	if (m_selection.numElem() < 2)
		return;

	maVec3 point(vec3_zero);
	for (const int pointIdx : m_selection)
		point += m_shape.points[pointIdx];
	point /= static_cast<float>(m_selection.numElem());

	const int part = m_shape.parts[m_selection[0]];
	m_selection.clear();
	m_selection.append(m_shape.points.append(point));
	m_shape.parts.append(part);
	if (m_symmetry && maAbs(point.x) >= s_shapeSideEps)
	{
		m_shape.points.append(point * maVec3(-1.0f, 1.0f, 1.0f));
		m_shape.parts.append(part);
	}
	Commit();
}

void CEGFManShapeEditor::RemovePoints()
{
	Array<int> pointIdxs(PP_SL);
	GetEditedPoints(pointIdxs);

	if (m_shape.concave)
	{
		// with the triangles that use them
		Array<int> indices(PP_SL);
		for (int i = 0; i < m_shape.indices.numElem(); i += 3)
		{
			const int* triangle = &m_shape.indices[i];
			if (arrayFindIndex(pointIdxs, triangle[0]) != -1 || arrayFindIndex(pointIdxs, triangle[1]) != -1 || arrayFindIndex(pointIdxs, triangle[2]) != -1)
				continue;
			indices.append(triangle, 3);
		}
		SetTriangles(m_shape.points, indices);
		return;
	}

	// a part goes away as a whole, the rest of the others must be a shape
	Array<EGFManShapePart> parts(PP_SL);
	const int numParts = GetNumParts();
	for (int i = 0; i < numParts; ++i)
	{
		EGFManShapePart part;
		for (int j = 0; j < m_shape.points.numElem(); ++j)
		{
			if (m_shape.parts[j] == i && arrayFindIndex(pointIdxs, j) == -1)
				part.points.append(m_shape.points[j]);
		}
		if (part.points.isEmpty())
			continue;
		if (!EGFManBuildHull(part.points, part.indices))
			return;
		parts.append(part);
	}
	if (pointIdxs.isEmpty() || parts.isEmpty())
		return;

	SetParts(parts);
	Commit();
}

void CEGFManShapeEditor::SelectParts()
{
	Array<int> selectedParts(PP_SL);
	for (const int pointIdx : m_selection)
		selectedParts.addUnique(m_shape.parts[pointIdx]);
	for (int i = 0; i < m_shape.points.numElem(); ++i)
	{
		if (arrayFindIndex(selectedParts, m_shape.parts[i]) != -1)
			m_selection.addUnique(i);
	}
}

//-------------------------------------------------------------------------------------------------
// Edits of a concave shape

// joins the same points, does nothing when no triangle is left
void CEGFManShapeEditor::SetTriangles(const Array<maVec3>& points, const Array<int>& indices)
{
	Array<maVec3> newPoints(PP_SL);
	Array<int> newIndices(PP_SL);
	EGFManWeldPoints(points, indices, newPoints, newIndices);
	if (newIndices.isEmpty())
		return;

	// the points that stay keep their selection
	Array<int> selection(PP_SL);
	for (const int pointIdx : m_selection)
	{
		const int newIdx = pointIdx < points.numElem() ? arrayFindIndex(newPoints, points[pointIdx]) : -1;
		if (newIdx != -1)
			selection.addUnique(newIdx);
	}

	m_gizmo.Cancel();
	m_selection.swap(selection);
	m_shape.points.swap(newPoints);
	m_shape.indices.swap(newIndices);
	m_shape.parts.setNum(m_shape.points.numElem());
	for (int& part : m_shape.parts)
		part = 0;
	Commit();
}

void CEGFManShapeEditor::SetConcave(bool concave)
{
	m_gizmo.Cancel();
	if (concave)
	{
		// the hulls are the first mesh
		m_selection.clear();
		m_shape.concave = true;
		SetTriangles(m_shape.points, m_shape.indices);
		return;
	}

	// the points of the mesh give their hull
	Array<int> indices(PP_SL);
	if (!EGFManBuildHull(m_shape.points, indices))
		return;
	m_shape.concave = false;
	Commit();
}

bool CEGFManShapeEditor::AreSelected(int triStart) const
{
	return IsSelected(m_shape.indices[triStart]) && IsSelected(m_shape.indices[triStart + 1]) && IsSelected(m_shape.indices[triStart + 2]);
}

void CEGFManShapeEditor::SplitEdge()
{
	if (m_selection.numElem() != 2)
		return;

	struct Split
	{
		int	from;
		int	to;
	};
	Array<Split> splits(PP_SL);
	splits.append({ m_selection[0], m_selection[1] });

	// the edge of the other side, not the same one across the middle plane
	if (m_symmetry)
	{
		auto getMirrored = [&](int pointIdx) { return maAbs(m_shape.points[pointIdx].x) < s_shapeSideEps ? pointIdx : FindMirrored(pointIdx); };
		const Split mirrored{ getMirrored(m_selection[0]), getMirrored(m_selection[1]) };
		if (mirrored.from != -1 && mirrored.to != -1 && IsSelected(mirrored.from) + IsSelected(mirrored.to) < 2)
			splits.append(mirrored);
	}

	Array<maVec3> points(PP_SL);
	Array<int> indices(PP_SL);
	points = m_shape.points;
	indices = m_shape.indices;
	int newPoint = -1;
	for (const Split& split : splits)
	{
		const int middle = points.append((points[split.from] + points[split.to]) * 0.5f);
		const int numIndices = indices.numElem();
		bool found = false;
		for (int i = 0; i < numIndices; ++i)
		{
			const int next = i - i % 3 + (i + 1) % 3;
			if (!(indices[i] == split.from && indices[next] == split.to) && !(indices[i] == split.to && indices[next] == split.from))
				continue;

			// the triangle keeps the first half of the edge, a new one has the second
			const int last = i - i % 3 + (i + 2) % 3;
			indices.append(middle);
			indices.append(indices[next]);
			indices.append(indices[last]);
			indices[next] = middle;
			found = true;
		}
		if (found && newPoint == -1)
			newPoint = middle;
	}
	if (newPoint == -1)
		return;

	m_selection.clear();
	m_selection.append(newPoint);
	SetTriangles(points, indices);
}

void CEGFManShapeEditor::MergePoints()
{
	if (m_selection.numElem() < 2)
		return;

	Array<maVec3> points(PP_SL);
	points = m_shape.points;

	// the points of the other side are merged there
	const maVec3 center = GetSelectionCenter();
	Array<int> pointIdxs(PP_SL);
	GetEditedPoints(pointIdxs);
	for (const int pointIdx : pointIdxs)
		points[pointIdx] = IsSelected(pointIdx) ? center : center * maVec3(-1.0f, 1.0f, 1.0f);
	SetTriangles(points, m_shape.indices);
}

void CEGFManShapeEditor::AddFace()
{
	if (m_selection.numElem() < 3)
		return;

	// the points in their order around the center, the face looks at the viewer
	const maVec3 center = GetSelectionCenter();
	maVec3 normal(vec3_zero);
	for (int i = 0; i < m_selection.numElem(); ++i)
	{
		for (int j = i + 1; j < m_selection.numElem(); ++j)
		{
			const maVec3 cross = maCross(m_shape.points[m_selection[i]] - center, m_shape.points[m_selection[j]] - center);
			if (maLength(cross) > maLength(normal))
				normal = cross;
		}
	}
	if (maLength(normal) < 1e-8f)
		return;
	normal = maNormalize(normal);
	if (maDot(normal, m_viewOrigin - center) < 0.0f)
		normal = -normal;

	const maVec3 axisX = maNormalize(m_shape.points[m_selection[0]] - center - normal * maDot(m_shape.points[m_selection[0]] - center, normal));
	const maVec3 axisY = maCross(normal, axisX);
	struct FacePoint
	{
		int		index;
		float	angle;
	};
	Array<FacePoint> face(PP_SL);
	for (const int pointIdx : m_selection)
	{
		const maVec3 offset = m_shape.points[pointIdx] - center;
		face.append({ pointIdx, maAtan2(maDot(offset, axisY), maDot(offset, axisX)) });
	}
	arraySort(face, [](const FacePoint& a, const FacePoint& b) { return sortCompare(a.angle, b.angle); });

	Array<int> indices(PP_SL);
	indices = m_shape.indices;
	auto addTriangle = [&](int a, int b, int c) {
		// not over a triangle of the same points
		for (int i = 0; i < m_shape.indices.numElem(); i += 3)
		{
			const int* triangle = &m_shape.indices[i];
			auto has = [&](int index) { return triangle[0] == index || triangle[1] == index || triangle[2] == index; };
			if (has(a) && has(b) && has(c))
				return;
		}
		indices.append(a);
		indices.append(b);
		indices.append(c);
	};
	for (int i = 1; i < face.numElem() - 1; ++i)
	{
		const int triangle[3] = { face[0].index, face[i].index, face[i + 1].index };
		addTriangle(triangle[0], triangle[1], triangle[2]);

		if (!m_symmetry)
			continue;
		int mirrored[3];
		bool onOtherSide = false;
		bool found = true;
		for (int j = 0; j < 3; ++j)
		{
			mirrored[j] = maAbs(m_shape.points[triangle[j]].x) < s_shapeSideEps ? triangle[j] : FindMirrored(triangle[j]);
			found = found && mirrored[j] != -1;
			onOtherSide = onOtherSide || !IsSelected(mirrored[j]);
		}
		if (found && onOtherSide)
			addTriangle(mirrored[0], mirrored[2], mirrored[1]);
	}
	SetTriangles(m_shape.points, indices);
}

void CEGFManShapeEditor::FlipFaces()
{
	for (int i = 0; i < m_shape.indices.numElem(); i += 3)
	{
		if (AreSelected(i))
			QuickSwap(m_shape.indices[i + 1], m_shape.indices[i + 2]);
	}
	Commit();
}

void CEGFManShapeEditor::SelectLinked()
{
	for (bool changed = true; changed; )
	{
		changed = false;
		for (const Edge& edge : m_edges)
		{
			if (IsSelected(edge.from) == IsSelected(edge.to))
				continue;
			m_selection.addUnique(edge.from);
			m_selection.addUnique(edge.to);
			changed = true;
		}
	}
}

//-------------------------------------------------------------------------------------------------
// Input

void CEGFManShapeEditor::SelectPoint(int pointIdx, bool ctrlDown)
{
	if (!ctrlDown)
		m_selection.clear();
	if (pointIdx == -1)
		return;

	const int foundIdx = arrayFindIndex(m_selection, pointIdx);
	if (foundIdx == -1)
		m_selection.append(pointIdx);
	else
		m_selection.removeIndex(foundIdx);
}

void CEGFManShapeEditor::CancelDrag()
{
	m_gizmo.Cancel();
	m_boxSelect = false;
}

bool CEGFManShapeEditor::UpdateGizmo(const EGFManShapeView& view)
{
	if (m_selection.isEmpty())
	{
		m_gizmo.Cancel();
		return false;
	}

	if (!m_gizmo.IsDragging())
	{
		// an orthographic view can't move along its own axis
		int axes = AXIS_ALL;
		for (int i = 0; view.ortho && i < 3; ++i)
		{
			if (maAbs(view.forward[i]) > 0.99f)
				axes &= ~(1 << i);
		}
		if (axes != m_gizmo.GetAxes())
			m_gizmo.SetMode(EGizmoMode::TRANSLATE, axes);
		m_gizmo.SetProps(identity3, GetSelectionCenter());
	}
	return true;
}

void CEGFManShapeEditor::HandleMouse(EGizmoMouseEvent event, const maVec2& mousePos, bool ctrlDown, const maVec3& rayStart, const maVec3& rayDir, float camDist, const EGFManShapeView& view)
{
	m_mousePos = mousePos;
	m_viewOrigin = view.ortho ? view.origin - view.forward * 1000.0f : view.origin;
	if (!m_boxSelect && UpdateGizmo(view) && m_gizmo.HandleMouse(event, rayStart, rayDir, camDist))
		return;

	if (event == GIZMO_MOUSE_DOWN)
	{
		m_boxStart = mousePos;
		m_boxSelect = true;
		return;
	}
	if (event != GIZMO_MOUSE_UP || !m_boxSelect)
		return;
	m_boxSelect = false;

	if (maDistance(m_boxStart, mousePos) <= ImGuiScaled(s_shapeClickDist))
	{
		int closest = -1;
		float closestDist = ImGuiScaled(s_shapePickDist);
		float closestDepth = F_INFINITY;
		for (int i = 0; i < m_shape.points.numElem(); ++i)
		{
			maVec2 screenPos;
			if (maPointToScreen(m_shape.points[i], screenPos, view.viewProj, view.size))
				continue;

			// of the points one behind another the front one
			const float dist = maDistance(screenPos, mousePos);
			const float depth = maDot(m_shape.points[i], view.forward);
			const bool samePlace = maAbs(dist - closestDist) < 1.0f;
			if (closest == -1 ? dist < closestDist : (samePlace ? depth < closestDepth : dist < closestDist))
			{
				closest = i;
				closestDist = dist;
				closestDepth = depth;
			}
		}
		SelectPoint(closest, ctrlDown);
		return;
	}

	// a box selects through the model
	if (!ctrlDown)
		m_selection.clear();
	const maRect box(maMin(m_boxStart, mousePos), maMax(m_boxStart, mousePos));
	for (int i = 0; i < m_shape.points.numElem(); ++i)
	{
		maVec2 screenPos;
		if (!maPointToScreen(m_shape.points[i], screenPos, view.viewProj, view.size) && box.Contains(screenPos))
			m_selection.addUnique(i);
	}
}

bool CEGFManShapeEditor::HandleKey(int key, bool ctrlDown, bool shiftDown)
{
	if (ctrlDown)
	{
		if (key == KEY_Z && !shiftDown)
			Undo();
		else if (key == KEY_Y || key == KEY_Z)
			Redo();
		else if (key == KEY_A)
		{
			m_selection.clear();
			for (int i = 0; i < m_shape.points.numElem(); ++i)
				m_selection.append(i);
		}
		else
			return false;
		return true;
	}

	if (key == KEY_ESCAPE)
	{
		if (m_gizmo.IsDragging() || m_boxSelect)
			CancelDrag();
		else if (m_selection.numElem())
			m_selection.clear();
		else
			return false;
		return true;
	}

	if (key == KEY_DELETE && !m_gizmo.IsDragging())
	{
		RemovePoints();
		return true;
	}
	return false;
}

//-------------------------------------------------------------------------------------------------
// Drawing

void CEGFManShapeEditor::Render(IGPURenderPassRecorder* recorder, ArrayCRef<maVec3> model, const EGFManShapeView& view) const
{
	// shaded by the normals, so the faces are seen
	if (m_opacity > 0.0f)
	{
		CEGFManOverlay overlay(recorder, PRIM_TRIANGLES, 3, true);
		overlay.SetTranslucent();
		const maVec3 lightDir = maNormalize(maVec3(0.4f, 1.0f, 0.6f));
		for (int i = 0; i < m_shape.indices.numElem(); i += 3)
		{
			const maVec3& a = m_shape.points[m_shape.indices[i]];
			const maVec3& b = m_shape.points[m_shape.indices[i + 1]];
			const maVec3& c = m_shape.points[m_shape.indices[i + 2]];
			const maVec3 cross = maCross(b - a, c - a);
			const float length = maLength(cross);

			// the faces of a mesh turned away are seen as missing
			if (m_shape.concave && maDot(cross, view.ortho ? -view.forward : view.origin - a) <= 0.0f)
				continue;

			const float shade = length > 1e-8f ? 0.65f + 0.35f * maDot(cross / length, lightDir) : 1.0f;
			const maVec3& partColor = s_shapePartColors[m_shape.parts[m_shape.indices[i]] % elementsOf(s_shapePartColors)];
			const ColorRGBA color(partColor * shade, m_opacity);
			overlay.Vertex(a, color);
			overlay.Vertex(b, color);
			overlay.Vertex(c, color);
		}
	}

	if (m_hullOutline)
	{
		CEGFManOverlay overlay(recorder, PRIM_TRIANGLES, 3, false);
		overlay.SetWireframe();
		for (const int index : m_shape.indices)
			overlay.Vertex(m_shape.points[index], s_shapeEdgeColor);
	}

	CEGFManOverlay lines(recorder, PRIM_LINES, 2, false);
	for (const Edge& edge : m_edges)
	{
		if (!m_hullOutline || !edge.open)
			continue;
		lines.Vertex(m_shape.points[edge.from], s_shapeOpenEdgeColor);
		lines.Vertex(m_shape.points[edge.to], s_shapeOpenEdgeColor);
	}

	if (m_sectionAxis == -1)
		return;

	Array<maVec3> triangles(PP_SL);
	for (const int index : m_shape.indices)
		triangles.append(m_shape.points[index]);

	Array<maVec3> section(PP_SL);
	EGFManMakeSection(model, m_sectionAxis, m_sectionPos, section);
	for (const maVec3& point : section)
		lines.Vertex(point, s_shapeModelSectionColor);

	section.clear();
	EGFManMakeSection(triangles, m_sectionAxis, m_sectionPos, section);
	for (const maVec3& point : section)
		lines.Vertex(point, s_shapeSectionColor);
}

void CEGFManShapeEditor::DrawGizmo(IGPURenderPassRecorder* recorder, const EGFManShapeView& view, float camDist)
{
	if (UpdateGizmo(view))
		m_gizmo.Draw(camDist, recorder);
}

void CEGFManShapeEditor::DrawPoints(ImDrawList* drawList, const ImVec2& viewportPos, const EGFManShapeView& view) const
{
	const ImVec2 viewportEnd(viewportPos.x + view.size.x, viewportPos.y + view.size.y);
	drawList->PushClipRect(viewportPos, viewportEnd, true);

	Array<bool> onHull(PP_SL);
	onHull.setNum(m_shape.points.numElem());
	for (bool& value : onHull)
		value = false;
	for (const int index : m_shape.indices)
		onHull[index] = true;

	for (int i = 0; i < m_shape.points.numElem(); ++i)
	{
		const ImU32 color = IsSelected(i) ? IMGUI_POINT_SELECTED : (onHull[i] ? IMGUI_POINT_NORMAL : IMGUI_POINT_INACTIVE);
		DbgPoint().Position(m_shape.points[i]).Radius(ImGuiScaled(s_shapePointRadius)).Color(color).OnTop(IsSelected(i));
	}

	if (m_boxSelect)
	{
		const maVec2 boxMin = maMin(m_boxStart, m_mousePos);
		const maVec2 boxMax = maMax(m_boxStart, m_mousePos);
		const ImVec2 rectMin(viewportPos.x + boxMin.x, viewportPos.y + boxMin.y);
		const ImVec2 rectMax(viewportPos.x + boxMax.x, viewportPos.y + boxMax.y);
		drawList->AddRectFilled(rectMin, rectMax, IM_COL32(255, 210, 30, 40));
		drawList->AddRect(rectMin, rectMax, IM_COL32(255, 210, 30, 255));
	}
	drawList->PopClipRect();
}

void CEGFManShapeEditor::DrawSectionUI(ArrayCRef<maVec3> model)
{
	static const char* const s_axisNames[] = { "Off", "Side (X)", "Top (Y)", "Front (Z)" };
	int axisItem = m_sectionAxis + 1;
	if (ImGui::Combo("Section", &axisItem, s_axisNames, elementsOf(s_axisNames)))
	{
		m_sectionAxis = axisItem - 1;
		m_sectionPos = 0.0f;
	}
	ImGui::SetItemTooltip("Cuts the model (yellow) and the shape (magenta) and shows their sizes there");
	if (m_sectionAxis == -1)
		return;

	maBox bounds;
	for (const maVec3& point : model)
		bounds.AddVertex(point);
	for (const maVec3& point : m_shape.points)
		bounds.AddVertex(point);
	ImGui::SliderFloat("Position", &m_sectionPos, bounds.minPoint[m_sectionAxis], bounds.maxPoint[m_sectionAxis], "%.3f m");

	Array<maVec3> triangles(PP_SL);
	for (const int index : m_shape.indices)
		triangles.append(m_shape.points[index]);

	Array<maVec3> modelSection(PP_SL);
	Array<maVec3> shapeSection(PP_SL);
	EGFManMakeSection(model, m_sectionAxis, m_sectionPos, modelSection);
	EGFManMakeSection(triangles, m_sectionAxis, m_sectionPos, shapeSection);

	maBox modelBounds;
	maBox shapeBounds;
	for (const maVec3& point : modelSection)
		modelBounds.AddVertex(point);
	for (const maVec3& point : shapeSection)
		shapeBounds.AddVertex(point);

	if (!ImGui::BeginTable("##shapeSection", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV))
		return;

	ImGui::TableSetupColumn("Size");
	ImGui::TableSetupColumn("Model");
	ImGui::TableSetupColumn("Shape");
	ImGui::TableSetupColumn("Difference");
	ImGui::TableHeadersRow();

	static const char* const s_sizeNames[] = { "Width", "Height", "Length" };
	for (int i = 0; i < 3; ++i)
	{
		if (i == m_sectionAxis)
			continue;

		const float modelSize = modelSection.numElem() ? modelBounds.GetSize()[i] : 0.0f;
		const float shapeSize = shapeSection.numElem() ? shapeBounds.GetSize()[i] : 0.0f;
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(s_sizeNames[i]);
		ImGui::TableNextColumn();
		ImGui::Text("%.3f", modelSize);
		ImGui::TableNextColumn();
		ImGui::Text("%.3f", shapeSize);
		ImGui::TableNextColumn();
		ImGui::Text("%+.3f", shapeSize - modelSize);
	}
	ImGui::EndTable();
}

void CEGFManShapeEditor::DrawConcaveUI()
{
	const int numSelected = m_selection.numElem();
	ImGui::BeginDisabled(numSelected != 2);
	if (ImGui::Button("Split edge"))
		SplitEdge();
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Adds a point in the middle of the edge between the two selected points");
	ImGui::SameLine();
	ImGui::BeginDisabled(numSelected < 2);
	if (ImGui::Button("Merge"))
		MergePoints();
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Joins the selected points in their center");
	ImGui::SameLine();
	ImGui::BeginDisabled(numSelected < 3);
	if (ImGui::Button("Add face"))
		AddFace();
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Fills the outline of the selected points, the face looks at the camera");

	ImGui::BeginDisabled(numSelected < 3);
	if (ImGui::Button("Flip faces"))
		FlipFaces();
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Turns the faces of the selected points over; the faces turned away from the camera are not filled");
	ImGui::SameLine();
	ImGui::BeginDisabled(numSelected == 0);
	if (ImGui::Button("Select linked"))
		SelectLinked();
	ImGui::SetItemTooltip("Selects the whole parts of the selected points");
	ImGui::SameLine();
	if (ImGui::Button("Remove (Del)"))
		RemovePoints();
	ImGui::SetItemTooltip("Removes the selected points with their faces");
	ImGui::EndDisabled();
}

void CEGFManShapeEditor::DrawConvexUI(ArrayCRef<maVec3> model)
{
	ImGui::BeginDisabled(m_selection.isEmpty());
	if (ImGui::Button("Fit width"))
		FitWidth(model);
	ImGui::SetItemTooltip("Moves the points sideways to the body outline");
	ImGui::SameLine();
	if (ImGui::Button("Vertical by top"))
		MakeVertical(true);
	ImGui::SetItemTooltip("Moves the lower half of the points sideways under the outline of the upper half");
	ImGui::SameLine();
	if (ImGui::Button("Vertical by bottom"))
		MakeVertical(false);
	ImGui::SetItemTooltip("Moves the upper half of the points sideways over the outline of the lower half");

	ImGui::BeginDisabled(m_selection.numElem() < 2);
	if (ImGui::Button("Add point"))
		AddPoint();
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("In the middle of the selected points; it makes the shape bigger when moved out of it");
	ImGui::SameLine();
	if (ImGui::Button("Remove (Del)"))
		RemovePoints();
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (GetNumParts() > 1)
	{
		ImGui::BeginDisabled(m_selection.isEmpty());
		if (ImGui::Button("Select part"))
			SelectParts();
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Selects all points of the convex parts the selected points are of");
		ImGui::SameLine();
	}
	if (ImGui::Button("Mirror +X to -X"))
		MirrorSide();
	ImGui::SetItemTooltip("Replaces the -X side of the whole shape with the mirrored +X side");
}

void CEGFManShapeEditor::DrawUI(ArrayCRef<maVec3> model)
{
	ImGui::BeginDisabled(m_historyPos == 0);
	if (ImGui::Button("Undo"))
		Undo();
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(m_historyPos + 1 >= m_history.numElem());
	if (ImGui::Button("Redo"))
		Redo();
	ImGui::EndDisabled();
	ImGui::SameLine();
	const int numParts = GetNumParts();
	if (numParts > 1)
		ImGui::Text("%d parts, %d points, %d triangles", numParts, m_shape.points.numElem(), m_shape.indices.numElem() / 3);
	else
		ImGui::Text("%d points, %d triangles", m_shape.points.numElem(), m_shape.indices.numElem() / 3);

	ImGui::Checkbox("Symmetry", &m_symmetry);
	ImGui::SetItemTooltip("The points on the other side of the X = 0 plane are edited too");
	ImGui::SameLine();
	ImGui::Checkbox("Edges", &m_hullOutline);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::SliderFloat("##opacity", &m_opacity, 0.0f, 1.0f, "opacity %.2f");

	bool concave = m_shape.concave;
	if (ImGui::Checkbox("Concave", &concave))
		SetConcave(concave);
	ImGui::SetItemTooltip("A mesh of triangles for static objects only, the physics can't move it");
	if (m_shape.concave)
	{
		int numOpen = 0;
		for (const Edge& edge : m_edges)
			numOpen += edge.open;
		if (numOpen)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("%d open edges (red)", numOpen);
		}
	}

	ImGui::SeparatorText("Section");
	DrawSectionUI(model);

	ImGui::SeparatorText("Make from the model");
	ImGui::TextDisabled("Of the body groups shown in the Model tab");
	Array<EGFManShapePart> parts(PP_SL);
	EGFManShapePart part;
	Array<maVec3>& points = part.points;
	Array<int>& indices = part.indices;
	if (m_shape.concave)
	{
		if (ImGui::Button("Mesh"))
			EGFManMakeMeshShape(model, m_meshTriangles, points, indices);
		ImGui::SetItemTooltip("The surface of the model, simplified to the number of triangles");
	}
	else
	{
		if (ImGui::Button("Car"))
			EGFManMakeCarShape(model, m_carParams, points);
		ImGui::SetItemTooltip("Vertical walls along the body outline, the roof as a ring of its own, no mirrors");
		ImGui::SameLine();
		if (ImGui::Button("Body + cabin"))
		{
			EGFManShapePart cabin;
			if (EGFManMakeCarBodyCabin(model, m_carParams, m_hullPoints, points, cabin.points))
				parts.append(cabin);
			else
				EGFManMakeCarShape(model, m_carParams, points);
		}
		ImGui::SetItemTooltip("The body and the cabin as two convex shapes of one object, without mirrors and wheel arches;\na car without a hood and a trunk is made by Car. Hull points is for the cabin");
	}
	ImGui::SameLine();
	if (ImGui::Button("Hull"))
		EGFManMakeHullShape(model, m_hullPoints, m_symmetry, points);
	ImGui::SetItemTooltip("The convex hull of the model with the limited number of points");
	ImGui::SameLine();
	if (ImGui::Button("Box"))
		EGFManMakeBoxShape(model, points);
	if (points.numElem() && (indices.numElem() || EGFManBuildHullPoints(points, indices)))
	{
		parts.append(part);
		SetParts(parts);
		Commit();
	}

	if (m_shape.concave)
	{
		ImGui::SliderInt("Mesh triangles", &m_meshTriangles, 12, 2000, "%d", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
	}
	else
	{
		ImGui::SliderFloat("Body top", &m_carParams.bodyTop, 0.1f, 1.0f, "%.2f of height", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SetItemTooltip("Car and Fit width: the body width is measured below this height, the mirrors must be above it");
		float toleranceCm = m_carParams.tolerance * 100.0f;
		if (ImGui::SliderFloat("Tolerance", &toleranceCm, 0.1f, 10.0f, "%.1f cm", ImGuiSliderFlags_AlwaysClamp))
			m_carParams.tolerance = toleranceCm * 0.01f;
		ImGui::SetItemTooltip("Car and Body: more tolerance, less points");
	}
	ImGui::SliderInt("Hull points", &m_hullPoints, 8, 128, "%d", ImGuiSliderFlags_AlwaysClamp);

	ImGui::SeparatorText("Selected points");
	if (m_selection.isEmpty())
	{
		ImGui::TextDisabled("Click a point or drag a box, Ctrl adds; Ctrl+A selects all");
	}
	else
	{
		maVec3 center = GetSelectionCenter();
		const maVec3 oldCenter = center;
		ImGui::DragFloat3(m_selection.numElem() == 1 ? "Position" : "Center", &center.x, 0.005f, 0.0f, 0.0f, "%.3f");
		if (ImGui::IsItemActivated())
		{
			m_dragPoints = m_shape.points;
			GetEditedPoints(m_dragIdxs);
			m_dragSide = oldCenter.x < -s_shapeSideEps ? -1.0f : 1.0f;
		}
		if (center != oldCenter && m_dragIdxs.numElem())
			MoveSelection(center - oldCenter);
		if (ImGui::IsItemDeactivatedAfterEdit())
			Commit();
	}

	if (m_shape.concave)
		DrawConcaveUI();
	else
		DrawConvexUI(model);
}
