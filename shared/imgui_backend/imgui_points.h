//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: Editable points: colors for all editors, points of maps and canvases
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "imgui_scale.h"

// the same in all editors, other colors tell the kind of the point
static constexpr ImU32 IMGUI_POINT_NORMAL = IM_COL32(255, 255, 255, 255);
static constexpr ImU32 IMGUI_POINT_SELECTED = IM_COL32(255, 210, 30, 255);
static constexpr ImU32 IMGUI_POINT_INACTIVE = IM_COL32(130, 130, 130, 255);

static constexpr float IMGUI_POINT_RADIUS = 6.5f;	// with the outline, pixels at the scale 1

// the points of a 3D scene are drawn by DbgPoint (IDebugOverlay.h) with the same look
inline void ImGuiDrawPoint(ImDrawList* drawList, const ImVec2& pos, ImU32 color = IMGUI_POINT_NORMAL)
{
	const float radius = ImGuiScaled(IMGUI_POINT_RADIUS);
	drawList->AddCircleFilled(pos, radius, IM_COL32(0, 0, 0, 255));
	drawList->AddCircleFilled(pos, radius * 0.75f, color);
}
