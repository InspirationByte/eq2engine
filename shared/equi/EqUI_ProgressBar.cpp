//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: EqUI progress bar
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "utils/KeyValues.h"
#include "EqUI_ProgressBar.h"

#include "EqUI_Manager.h"

#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/MeshBuilder.h"

namespace equi
{

ProgressBar::ProgressBar()
	: IUIControl() 
{
	m_value = 0.5f;
	m_color = color_white;
}

void ProgressBar::Parse(const KVSection& sec)
{
	BaseClass::Parse(sec);

	m_color = KV_GetVector4D(sec.FindSection("color"), 0, m_color);
	m_value = KV_GetValueFloat(sec.FindSection("value"), 0, m_value);
}

void ProgressBar::DrawSelf(const maIntRect& _rect, IGPURenderPassRecorder* rendPassRecorder)
{
	maRect rect(_rect);

	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh());

	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(g_matSystem->GetDefaultMaterial());

	MatSysDefaultRenderPass defaultRenderPass;
	defaultRenderPass.blendMode = SHADER_BLEND_TRANSLUCENT;
	defaultRenderPass.cullMode = CULL_NONE;

	meshBuilder.Begin(PRIM_TRIANGLE_STRIP);

	MeshAddSmoothRectangle(meshBuilder, rect, rect, ColorRGBA(0.435f, 0.435f, 0.435f, m_color.w * 0.25f));

	float percentage = m_value;

	if (percentage > 0)
	{
		maRect fillRect(maVec2(rect.leftTop.x, rect.leftTop.y), 
							 maVec2(maLerp(rect.leftTop.x, rect.rightBottom.x, percentage), rect.rightBottom.y));

		// draw damage bar foreground
		MeshAddSmoothRectangle(meshBuilder, fillRect, fillRect, m_color);
	}

	if (meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(rendPassRecorder, &defaultRenderPass));
}

}

DECLARE_EQUI_CONTROL(progressBar, ProgressBar)