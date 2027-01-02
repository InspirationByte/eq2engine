//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: EGUI label
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "utils/KeyValues.h"
#include "EqUI_Label.h"

#include "EqUI_Manager.h"
#include "font/FontLayoutBuilders.h"

#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/MeshBuilder.h"

namespace equi
{

// drawn rectangle
maIntRect Label::GetClientScissorRectangle(int depth, const RenderContextAbstract& context) const
{
	maIntRect clientRect = GetClientRectangle();

	// apply line height offset
	{
		FontStyleParam style;
		GetCalcFontStyle(style);

		const float lineHeight = GetFont()->GetLineHeight(style);
		clientRect.leftTop.y -= lineHeight * 0.5f;
	}

	if (m_clipTransform)
		clientRect = TransformScissorRectangle(clientRect, context.transformStack[depth]);

	if (!m_parent || !m_parent->IsClipsChilds())
	{
		return clientRect;
	}

	const maIntRect parentRect = m_parent->GetClientScissorRectangle(depth - 1, context);
	return ClipScissorRectangle(clientRect, parentRect);
}

void Label::DrawSelf( const maIntRect& rect, IGPURenderPassRecorder* rendPassRecorder)
{
	if (!m_labelText.IsValid() || m_labelText.Length() == 0)
		return;

	CRectangleTextLayoutBuilder rectLayout;
	rectLayout.SetRectangle(maRect(rect));

	IEqFont* font = GetFont();
	FontStyleParam style;
	GetCalcFontStyle(style);

	style.layoutBuilder = &rectLayout;

	maIntVec2 pos = rect.GetLeftTop() + maIntVec2(0, font->GetLineHeight(style)*0.5f);

	// draw label
	font->SetupRenderText(m_labelText, pos, style, rendPassRecorder);
}

};

DECLARE_EQUI_CONTROL(label, Label)
