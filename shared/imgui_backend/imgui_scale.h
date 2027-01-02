//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: Sizes of ImGui interfaces at the DPI scale (imgui_scale)
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include <imgui.h>

// The style and the fonts are scaled by the ImGui host. Sizes written in the code are
// made for the scale 1 and have to go through these functions.

// factor for line thickness, radiuses and other sizes that may be fractional
inline float ImGuiScale()
{
	return ImGui::GetStyle().FontScaleDpi;
}

// size in whole pixels
inline float ImGuiScaled(float size)
{
	return maFloor(size * ImGuiScale() + 0.5f);
}

inline ImVec2 ImGuiScaled(float x, float y)
{
	return ImVec2(ImGuiScaled(x), ImGuiScaled(y));
}
