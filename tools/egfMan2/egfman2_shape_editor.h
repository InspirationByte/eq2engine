//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - editor of a collision shape over the model
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "input/EditGizmo.h"
#include "egfman2_shape.h"

class IGPURenderPassRecorder;
struct ImDrawList;
struct ImVec2;

// The view the editor picks and draws the points in, viewport pixels
struct EGFManShapeView
{
	maMat4	viewProj;
	maVec2	size;
	maVec3	origin;
	maVec3	forward;
	bool	ortho{ false };
};

// A convex shape is a set of points, their hull is built again after every change, so it is always
// convex as the game makes it. The points inside the hull stay until the shape is saved. It may have
// several parts, each point is of one part and each part is a hull of its own (a compound). A concave
// shape is a mesh, its triangles stay as they are and are edited by the selected points. With the
// symmetry an edit of a point is mirrored to the point on the other side of the X = 0 plane.
class CEGFManShapeEditor
{
public:
	CEGFManShapeEditor();

	void			Open(ArrayCRef<EGFManShapePart> parts, bool concave);
	void			Close();
	bool			IsOpen() const { return m_open; }

	bool			IsConcave() const { return m_shape.concave; }

	// the parts without the unused points; false when the shape is empty
	bool			GetShape(Array<EGFManShapePart>& parts) const;

	// true once after a finished edit, undo or redo
	bool			PopEdited();

	void			Undo();
	void			Redo();

	// model: the triangles of the shown model
	void			DrawUI(ArrayCRef<maVec3> model);
	void			DrawPoints(ImDrawList* drawList, const ImVec2& viewportPos, const EGFManShapeView& view) const;
	void			Render(IGPURenderPassRecorder* recorder, ArrayCRef<maVec3> model, const EGFManShapeView& view) const;
	void			DrawGizmo(IGPURenderPassRecorder* recorder, const EGFManShapeView& view, float camDist);

	// the gizmo, then the selection of points: a click or a box, Ctrl adds to the selection
	void			HandleMouse(EGizmoMouseEvent event, const maVec2& mousePos, bool ctrlDown, const maVec3& rayStart, const maVec3& rayDir, float camDist, const EGFManShapeView& view);
	bool			HandleKey(int key, bool ctrlDown, bool shiftDown);
	bool			IsDragging() const { return m_boxSelect || m_gizmo.IsDragging(); }
	const maVec3&	GetGizmoPosition() const { return m_gizmo.m_transform.t; }
	void			CancelDrag();

private:
	struct Shape
	{
		Array<maVec3>	points{ PP_SL };
		Array<int>		parts{ PP_SL };		// of the points
		Array<int>		indices{ PP_SL };	// of a convex shape: the hulls
		bool			concave{ false };
	};

	struct Edge
	{
		int		from;
		int		to;
		bool	open;		// of one triangle, a mesh has a hole there
	};

	void			SetShape(const Shape& shape);
	void			SetParts(ArrayCRef<EGFManShapePart> parts);
	void			SelectParts();
	int				GetNumParts() const;
	void			Commit();
	void			PointsChanged();
	bool			UpdateGizmo(const EGFManShapeView& view);

	bool			IsSelected(int pointIdx) const { return arrayFindIndex(m_selection, pointIdx) != -1; }
	void			SelectPoint(int pointIdx, bool ctrlDown);
	maVec3			GetSelectionCenter() const;

	// the selected points and, with the symmetry, the points on the other side
	void			GetEditedPoints(Array<int>& pointIdxs) const;
	int				FindMirrored(int pointIdx) const;

	void			MoveSelection(const maVec3& movement);
	void			FitWidth(ArrayCRef<maVec3> model);
	void			MakeVertical(bool byTop);
	void			MirrorSide();
	void			AddPoint();

	// a concave shape
	void			SetConcave(bool concave);
	void			SplitEdge();
	void			MergePoints();
	void			AddFace();
	void			FlipFaces();
	void			SelectLinked();
	void			SetTriangles(const Array<maVec3>& points, const Array<int>& indices);
	bool			AreSelected(int triStart) const;
	void			DrawConcaveUI();
	void			DrawConvexUI(ArrayCRef<maVec3> model);

	void			RemovePoints();
	void			DrawSectionUI(ArrayCRef<maVec3> model);

	Shape			m_shape;
	Array<Edge>		m_edges{ PP_SL };
	Array<int>		m_selection{ PP_SL };
	maVec3			m_viewOrigin{ 0.0f };		// new faces look at it

	// every finished edit, m_historyPos is the shown one
	Array<Shape>	m_history{ PP_SL };
	int				m_historyPos{ 0 };

	CEditGizmo		m_gizmo;
	Array<maVec3>	m_dragPoints{ PP_SL };		// before the drag
	Array<int>		m_dragIdxs{ PP_SL };
	float			m_dragSide{ 1.0f };			// the side of the gizmo, X moves the other side back
	maVec2			m_mousePos{ 0.0f };
	maVec2			m_boxStart{ 0.0f };
	bool			m_boxSelect{ false };

	EGFManCarShapeParams	m_carParams;
	int				m_hullPoints{ 32 };
	int				m_meshTriangles{ 200 };
	float			m_opacity{ 0.35f };
	bool			m_symmetry{ true };
	bool			m_hullOutline{ true };
	int				m_sectionAxis{ -1 };
	float			m_sectionPos{ 0.0f };

	bool			m_open{ false };
	bool			m_edited{ false };
};
