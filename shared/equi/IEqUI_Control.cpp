//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: EGUI panel
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "core/ILocalize.h"
#include "core/IConsoleCommands.h"
#include "core/ConVar.h"
#include "utils/KeyValues.h"
#include "IEqUI_Control.h"

#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/MeshBuilder.h"

#include "render/IDebugOverlay.h"
#include "font/IFontCache.h"
#include "EqUI_Manager.h"
#include "EqUI_Panel.h"

DECLARE_CVAR(equi_smoothEdges, "1", "Smooth the slanted edges of images and shapes", CV_ARCHIVE);

namespace equi
{
/*
DECLARE_KEYVALUES_FLAGS_DESC(EBordersFlagsDesc)
BEGIN_KEYVALUES_FLAGS_DESC(EBordersFlagsDesc)
	KV_FLAG_DESC(UI_BORDER_LEFT, "left")
	KV_FLAG_DESC(UI_BORDER_TOP, "top")
	KV_FLAG_DESC(UI_BORDER_RIGHT, "right")
	KV_FLAG_DESC(UI_BORDER_BOTTOM, "bottom")
	KV_FLAG_DESC(UI_BORDER_LEFT | UI_BORDER_TOP | UI_BORDER_RIGHT | UI_BORDER_BOTTOM, "all")
END_KEYVALUES_FLAGS_DESC

DECLARE_KEYVALUES_FLAGS_DESC(EAlignmentFlagsDesc)
BEGIN_KEYVALUES_FLAGS_DESC(EAlignmentFlagsDesc)
	KV_FLAG_DESC(UI_ALIGN_LEFT, "left")
	KV_FLAG_DESC(UI_ALIGN_TOP, "top")
	KV_FLAG_DESC(UI_ALIGN_RIGHT, "right")
	KV_FLAG_DESC(UI_ALIGN_BOTTOM, "bottom")
	KV_FLAG_DESC(UI_ALIGN_HCENTER, "hcenter")
	KV_FLAG_DESC(UI_ALIGN_VCENTER, "vcenter")
END_KEYVALUES_FLAGS_DESC

DECLARE_KEYVALUES_FLAGS_DESC(EScalingModeFlagsDesc)
BEGIN_KEYVALUES_FLAGS_DESC(EScalingModeFlagsDesc)
	KV_FLAG_DESC(UI_SCALING_NONE, "none")
	KV_FLAG_DESC(UI_SCALING_INHERIT, "inherit")
	KV_FLAG_DESC(UI_SCALING_INHERIT_MIN, "inherit_min")
	KV_FLAG_DESC(UI_SCALING_INHERIT_MAX, "inherit_max")
	KV_FLAG_DESC(UI_SCALING_ASPECT_MIN, "aspect_min")
	KV_FLAG_DESC(UI_SCALING_ASPECT_MAX, "aspect_max")
	KV_FLAG_DESC(UI_SCALING_ASPECT_W, "aspectw")
	KV_FLAG_DESC(UI_SCALING_ASPECT_H, "aspecth")
	KV_FLAG_DESC(UI_SCALING_ASPECT_H, "uniform")
END_KEYVALUES_FLAGS_DESC
*/

IUIControl::IUIControl()
{
}

IUIControl::~IUIControl()
{
	ClearChilds(true);
}

const char*	IUIControl::GetLabel() const
{
	return m_label;
}

void IUIControl::SetLabel(const char* pszLabel)
{
	if (!pszLabel)
		return;

	if (!m_label.Compare(pszLabel))
		return;

	if (*pszLabel == '#')
	{
		AnsiUnicodeConverter(m_labelTextValue, pszLabel + 1);
		m_labelText = g_localizer->GetTokenString(pszLabel + 1, m_labelTextValue);
	}
	else
	{
		AnsiUnicodeConverter(m_labelTextValue, pszLabel);
		m_labelText = m_labelTextValue;
	}
	m_label = pszLabel;
}

const wchar_t* IUIControl::GetLabelText() const
{
	return m_labelText;
}

void IUIControl::SetLabelText(const wchar_t* pszLabel)
{
	if (!m_labelText.Compare(pszLabel))
		return;

	m_labelTextValue = pszLabel;
	m_labelText = m_labelTextValue;
	AnsiUnicodeConverter(m_label, m_labelText);
}

void IUIControl::InitFonts(const KVSection& sec)
{
	auto ParseFontDef = [this](FontProps& fontProps, const KVSection* fontSec, const KVSection* textParamsSec) {
		if (fontSec)
		{
			EqStringRef fontName;
			int fontSize = 20;
			const int valueCnt = fontSec->GetValues(fontName, fontSize);

			const FontProps* foundFontProps = (valueCnt == 1) ? FindFont(fontName, m_name) : nullptr;

			if (foundFontProps)
			{
				fontProps = *foundFontProps;
			}
			else
			{
				int styleFlags = 0;
				for (EqStringRef fontFlag : fontSec->Values<EqStringRef>(1))
				{
					if (!fontFlag.CompareCaseIns("bold"))
						styleFlags |= TEXT_STYLE_BOLD;
					else if (!fontFlag.CompareCaseIns("italic"))
						styleFlags |= TEXT_STYLE_ITALIC;
				}

				fontProps.font = g_fontCache->GetFont(fontName, fontSize, styleFlags, false);
			}
		}

		if (textParamsSec)
		{
			EqStringRef textCase;
			textParamsSec->Get("textCase").GetValues(textCase);

			if (!textCase.CompareCaseIns("upper") || !textCase.CompareCaseIns("upperCase"))
				fontProps.textCase = FontProps::UPPER_CASE;
			else if (!textCase.CompareCaseIns("lower") || !textCase.CompareCaseIns("lowerCase"))
				fontProps.textCase = FontProps::LOWER_CASE;

			textParamsSec->Get("fontScale").GetValues(fontProps.fontScale);
			textParamsSec->Get("textColor").GetValues(fontProps.textColor);
			textParamsSec->Get("textMonospace").GetValues(fontProps.monoSpace);
			textParamsSec->Get("textWeight").GetValues(fontProps.textWeight);
			textParamsSec->Get("textShadowColor").GetValues(fontProps.shadowColor);
			textParamsSec->Get("textShadowOffset").GetValues(fontProps.shadowOffset);
			textParamsSec->Get("textShadowWeight").GetValues(fontProps.shadowWeight);
		}
	};

	// parse fonts if any
	const KVSection* fontsSec = sec.FindSection("fonts");
	if (fontsSec)
	{
		for (const KVSection& fontSec : fontsSec->Keys())
		{
			FontProps fontProps;
			ParseFontDef(fontProps, &fontSec, &fontSec);

			const uint fontId = StringId(fontSec.GetName(), true);
			m_fontCollection.insert(fontId, fontProps);
		}
	}

	ParseFontDef(m_font, sec.FindSection("font"), &sec);

	const KVSection* textAlignSec = sec.FindSection("textAlign");
	if (textAlignSec)
	{
		m_font.textAlignment = 0;
		for (EqStringRef alignVal : textAlignSec->Values<EqStringRef>())
		{
			if (!alignVal.CompareCaseIns("left"))
				m_font.textAlignment |= TEXT_ALIGN_LEFT;
			else if (!alignVal.CompareCaseIns("top"))
				m_font.textAlignment |= TEXT_ALIGN_TOP;
			else if (!alignVal.CompareCaseIns("right"))
				m_font.textAlignment |= TEXT_ALIGN_RIGHT;
			else if (!alignVal.CompareCaseIns("bottom"))
				m_font.textAlignment |= TEXT_ALIGN_BOTTOM;
			else if (!alignVal.CompareCaseIns("vcenter"))
				m_font.textAlignment |= TEXT_ALIGN_VCENTER;
			else if (!alignVal.CompareCaseIns("hcenter"))
				m_font.textAlignment |= TEXT_ALIGN_HCENTER;
			else if (!alignVal.CompareCaseIns("center"))
				m_font.textAlignment |= TEXT_ALIGN_HCENTER | TEXT_ALIGN_VCENTER;
		}
	}
}

void IUIControl::InitFromKeyValues(const KVSection& sec, bool keepElements)
{
	if (!keepElements)
		ClearChilds(true);

	Parse(sec);
	InitChildItems(sec, keepElements);
}

void IUIControl::Parse(const KVSection& sec)
{
	EqStringRef elementName;
	if (!CString::CompareCaseIns(sec.GetName(), "child"))
		sec.GetValuesAt(1, elementName);
	else
		sec.GetValuesAt(0, elementName);

	if (elementName)
		SetName(elementName);

	EqStringRef label;
	if (sec.Get("label").GetValues(label))
		SetLabel(label);

	m_clipChilds = m_parent ? m_parent->m_clipChilds : m_clipChilds;
	m_clipTransform = m_parent ? m_parent->m_clipTransform : m_clipTransform;

	sec.Get("position").GetValues(m_position);
	sec.Get("size").GetValues(m_size);
	sec.Get("visible").GetValues(m_visible);
	sec.Get("selfvisible").GetValues(m_selfVisible);
	sec.Get("clipChilds").GetValues(m_clipChilds);
	sec.Get("clipTransform").GetValues(m_clipTransform);

	m_sizeReal = m_size;

	const KVSection* commandSec = sec.FindSection("command");
	if (commandSec)
	{
		// NOTE: command event always have UID == 0
		EvtHandler& evt = m_eventCallbacks.append();
		evt.callback = CommandCb;
		evt.name = "command";
		evt.uid = 0;

		for (EqStringRef command : commandSec->Values<EqStringRef>())
			evt.args.append(command);
	}

	//------------------------------------------------------------------------------

	const KVSection* anchorsSec = sec.FindSection("anchors");
	if (anchorsSec)
	{
		m_anchors = 0;
		for (EqStringRef anchorVal : anchorsSec->Values<EqStringRef>())
		{
			if (!anchorVal.CompareCaseIns("left"))
				m_anchors |= UI_BORDER_LEFT;
			else if (!anchorVal.CompareCaseIns("top"))
				m_anchors |= UI_BORDER_TOP;
			else if (!anchorVal.CompareCaseIns("right"))
				m_anchors |= UI_BORDER_RIGHT;
			else if (!anchorVal.CompareCaseIns("bottom"))
				m_anchors |= UI_BORDER_BOTTOM;
			else if (!anchorVal.CompareCaseIns("all"))
				m_anchors = (UI_BORDER_LEFT | UI_BORDER_TOP | UI_BORDER_RIGHT | UI_BORDER_BOTTOM);
		}
	}

	//------------------------------------------------------------------------------
	const KVSection* alignSec = sec.FindSection("align");
	if (alignSec)
	{
		m_alignment = 0;
		for (EqStringRef alignVal : alignSec->Values<EqStringRef>())
		{
			if (!alignVal.CompareCaseIns("left"))
				m_alignment |= UI_ALIGN_LEFT;
			else if (!alignVal.CompareCaseIns("top"))
				m_alignment |= UI_ALIGN_TOP;
			else if (!alignVal.CompareCaseIns("right"))
				m_alignment |= UI_ALIGN_RIGHT;
			else if (!alignVal.CompareCaseIns("bottom"))
				m_alignment |= UI_ALIGN_BOTTOM;
			else if (!alignVal.CompareCaseIns("hcenter"))
				m_alignment |= UI_ALIGN_HCENTER;
			else if (!alignVal.CompareCaseIns("vcenter"))
				m_alignment |= UI_ALIGN_VCENTER;
			else if (!alignVal.CompareCaseIns("center"))
				m_alignment = UI_ALIGN_HCENTER | UI_ALIGN_VCENTER;
		}
	}

	//------------------------------------------------------------------------------
	const KVSection* transformSec = sec.FindSection("transform");
	if (transformSec)
	{
		const float rotateVal = KV_GetValueFloat(transformSec->FindSection("rotate"), 0.0f);
		const maVec2 scaleVal = KV_GetVector2D(transformSec->FindSection("elementScale"), 0, 1.0f);
		const maVec2 translate = KV_GetVector2D(transformSec->FindSection("translate"), 0, 0.0f);

		// "skew x;" or "skew x y;" in degrees, a missing y reads as 0
		const maVec2 skewVal = KV_GetVector2D(transformSec->FindSection("skew"), 0, 0.0f);

		SetTransform(translate, scaleVal, rotateVal);
		SetSkew(skewVal);
	}

	//------------------------------------------------------------------------------

	InitFonts(sec);

	//------------------------------------------------------------------------------

	const KVSection* scalingSec = sec.FindSection("scaling");
	if (scalingSec)
	{
		m_scaling = UI_SCALING_NONE;

		EqStringRef scalingValue = KV_GetValueString(scalingSec, 0, "none");

		if (!scalingValue.CompareCaseIns("aspectw"))
			m_scaling = UI_SCALING_ASPECT_W;
		else if (!scalingValue.CompareCaseIns("aspecth") || !scalingValue.CompareCaseIns("uniform"))
			m_scaling = UI_SCALING_ASPECT_H;
		else if (!scalingValue.CompareCaseIns("inherit"))
			m_scaling = UI_SCALING_INHERIT;
		else if (!scalingValue.CompareCaseIns("inherit_min"))
			m_scaling = UI_SCALING_INHERIT_MIN;
		else if (!scalingValue.CompareCaseIns("inherit_max"))
			m_scaling = UI_SCALING_INHERIT_MAX;
		else if (!scalingValue.CompareCaseIns("aspect_min"))
			m_scaling = UI_SCALING_ASPECT_MIN;
		else if (!scalingValue.CompareCaseIns("aspect_max"))
			m_scaling = UI_SCALING_ASPECT_MAX;
	}

}

void IUIControl::InitChildItems(const KVSection& sec, bool keepElements)
{
	// walk for childs
	for (const KVSection& childSec : sec.Keys("child"))
	{
		EqStringRef childClass;
		EqStringRef childName;
		if (childSec.GetValues(childClass, childName) < 1)
		{
			MsgError("eqUI error: Can't create child without class name");
			continue;
		}

		// add childs from file
		if (!childClass.CompareCaseIns("file"))
		{
			KVSection section;
			if (!equi::Manager->LoadLayoutFile(childName, section))
			{
				MsgWarning("EqUI warning: file %s requested by element %s not found\n", childName.ToCString(), m_name.ToCString());
				continue;
			}

			InitFonts(section);
			InitChildItems(section, true);
			continue;
		}

		bool isNewControl = false;
		IUIControl* control = nullptr;
		if (childName)
		{
			// try find existing child and override it
			control = FindChild(childName);

			// replace is class is not matching
			if (control && childClass.CompareCaseIns(control->GetClassname()))
			{
				if (control) // replace children if it has different class
					RemoveChild(control);

				control = equi::Manager->CreateElement(childClass);
				isNewControl = true;
			}
		}
		
		if(!control)
		{
			control = equi::Manager->CreateElement(childClass);
			isNewControl = true;
		}

		if (!control)
			continue;

		if(isNewControl)
		{
			AddChild(control);
		}

		control->InitFromKeyValues(childSec, keepElements);
	}
}

const IUIControl::FontProps* IUIControl::FindFont(const char* name, const char* requestedBy) const
{
	const uint fontId = StringId(name, true);
	auto fontIt = m_fontCollection.find(fontId);
	if (!fontIt.atEnd())
		return &(*fontIt);

	if (m_parent)
		return m_parent->FindFont(name, requestedBy);

	MsgWarning("EqUI warning: Font %s requested by element %s not found\n", name, requestedBy);

	return nullptr;
}

void IUIControl::SetSize(const maIntVec2 &size)
{
	if (m_size == size)
		return;
	m_size = size;

	m_sizeDiff = m_size - m_sizeReal;
	m_sizeDiffPerc = maVec2(m_size) / maVec2(m_sizeReal);
}

void IUIControl::SetPosition(const maIntVec2 &pos)
{
	m_position = pos;
}

void IUIControl::SetRectangle(const maIntRect& rect)
{
	SetPosition(rect.leftTop);
	SetSize(rect.rightBottom - m_position);
}

// sets new transformation. Set all zeros to reset
void IUIControl::SetTransform(const maVec2& translateVal, const maVec2& scaleVal, float rotateVal)
{
	m_transform.translation = translateVal;
	m_transform.scale = scaleVal;
	m_transform.rotation = rotateVal;
}

static constexpr float UI_MAX_SKEW_DEGREES = 80.0f;

void IUIControl::SetSkew(const maVec2& skewDegrees)
{
	m_transform.skew.x = maClamp(skewDegrees.x, -UI_MAX_SKEW_DEGREES, UI_MAX_SKEW_DEGREES);
	m_transform.skew.y = maClamp(skewDegrees.y, -UI_MAX_SKEW_DEGREES, UI_MAX_SKEW_DEGREES);
}

maVec2 IUIControl::GetSkew() const
{
	return m_transform.skew;
}

bool IUIControl::IsVisible() const
{
	if(m_parent)
		return m_parent->IsVisible() && m_visible;

	return m_visible;
}

bool IUIControl::IsEnabled() const
{
	if(m_parent)
		return m_parent->IsEnabled() && m_enabled;

	return m_enabled;
}

const maIntVec2& IUIControl::GetSize() const
{
	return m_size;
}

const maIntVec2& IUIControl::GetPosition() const
{
	return m_position;
}

maIntRect IUIControl::GetRectangle() const
{
	return maIntRect(m_position, m_position + m_size);
}

void IUIControl::ResetSizeDiffs()
{
	m_sizeDiff = 0;
	m_sizeDiffPerc = 1.0f;
}

const maVec2& IUIControl::GetSizeDiff() const 
{
	return m_sizeDiff;
}

const maVec2& IUIControl::GetSizeDiffPerc() const
{
	return m_sizeDiffPerc;
}

maVec2 IUIControl::CalcScaling() const
{
	if(!m_parent)
		return maVec2(1.0f, 1.0f);

	maVec2 scale(m_parent->m_sizeDiffPerc);

	if(Manager->GetRootPanel() == m_parent)
		return maVec2(1.0f, 1.0f);

	maVec2 parentScaling = m_parent->CalcScaling();

	switch (m_scaling)
	{
		case UI_SCALING_INHERIT_MIN:
		{
			parentScaling = maVec2(maMin(parentScaling.x, parentScaling.y));
			break;
		}
		case UI_SCALING_INHERIT_MAX:
		{
			parentScaling = maVec2(maMax(parentScaling.x, parentScaling.y));
			break;
		}
		case UI_SCALING_ASPECT_W:
		{
			const float aspectCorrection = scale.x / scale.y;
			scale.y *= aspectCorrection;
			break;
		}
		case UI_SCALING_ASPECT_H:
		{
			const float aspectCorrection = scale.y / scale.x;
			scale.x *= aspectCorrection;
			break;
		}
		case UI_SCALING_ASPECT_MIN:
		{
			const float aspectCorrectionW = scale.x / scale.y;
			const float aspectCorrectionH = scale.y / scale.x;

			if (aspectCorrectionW < aspectCorrectionH)
				scale.x *= aspectCorrectionH;
			else
				scale.y *= aspectCorrectionW;
			break;
		}
		case UI_SCALING_ASPECT_MAX:
		{
			const float aspectCorrectionW = scale.x / scale.y;
			const float aspectCorrectionH = scale.y / scale.x;

			if (aspectCorrectionW > aspectCorrectionH)
				scale.x *= aspectCorrectionH;
			else
				scale.y *= aspectCorrectionW;
			break;
		}
	}

	return scale * parentScaling;
}

maIntRect IUIControl::GetClientRectangle() const
{
	const maVec2 scale = CalcScaling();

	const maIntVec2 scaledSize(m_size * scale);
	const maIntVec2 scaledPos(m_position * scale);

	maIntRect thisRect(scaledPos, scaledPos + scaledSize);

	if (!m_parent)
		return thisRect;

	// move by anchor border
	if (m_anchors > 0)
	{
		const maIntVec2 parentSizeDiff = m_parent->m_sizeDiff;

		const maIntVec2 offsetAnchorsLT((m_anchors & UI_BORDER_LEFT) > 0, (m_anchors & UI_BORDER_TOP) > 0);
		const maIntVec2 offsetAnchorsRB((m_anchors & UI_BORDER_RIGHT) > 0, (m_anchors & UI_BORDER_BOTTOM) > 0);

		const maVec2 anchorSizeLT = parentSizeDiff * offsetAnchorsLT;
		const maVec2 anchorSizeRB = parentSizeDiff * offsetAnchorsRB;

		// apply offset of each bound based on anchors
		// all anchors enabled will just stretch elements
		thisRect.leftTop += anchorSizeRB - anchorSizeLT;
		thisRect.rightBottom += anchorSizeRB;
	}

	const maIntRect parentRect = m_parent->GetClientRectangle();

	// compute alignment to the parent client rectangle
	if(m_alignment & UI_ALIGN_LEFT)
	{
		thisRect.leftTop.x += parentRect.leftTop.x;
		thisRect.rightBottom.x += parentRect.leftTop.x;
	} 
	else if(m_alignment & UI_ALIGN_RIGHT)
	{
		thisRect.leftTop.x += parentRect.rightBottom.x - scaledSize.x - scaledPos.x * 2;
		thisRect.rightBottom.x += parentRect.rightBottom.x - scaledSize.x - scaledPos.x * 2;
	}
	else if (m_alignment & UI_ALIGN_HCENTER)
	{
		const maIntVec2 center = parentRect.GetCenter();
		thisRect.leftTop.x += center.x - scaledSize.x / 2;
		thisRect.rightBottom.x += center.x - scaledSize.x / 2;
	}

	if (m_alignment & UI_ALIGN_TOP)
	{
		thisRect.leftTop.y += parentRect.leftTop.y;
		thisRect.rightBottom.y += parentRect.leftTop.y;
	}
	else if(m_alignment & UI_ALIGN_BOTTOM)
	{
		thisRect.leftTop.y += parentRect.rightBottom.y - scaledSize.y - scaledPos.y * 2;
		thisRect.rightBottom.y += parentRect.rightBottom.y - scaledSize.y - scaledPos.y * 2;
	}
	else if (m_alignment & UI_ALIGN_VCENTER)
	{
		const maIntVec2 center = parentRect.GetCenter();
		thisRect.leftTop.y += center.y - scaledSize.y / 2;
		thisRect.rightBottom.y += center.y - scaledSize.y / 2;
	}

	return thisRect;
}

maIntRect IUIControl::TransformScissorRectangle(const maIntRect& rect, const maMat4& transform)
{
	// transform scissor rectangle accordingly
	maIntRect ret;
	for (int i = 0; i < 4; ++i)
	{
		const maVec2 vertex = rect.GetVertex(i);
		ret.AddVertex(maTransformPointTransposed(maVec3(vertex, 0.0f), transform).xy());
	}
	return ret;
}

maIntRect IUIControl::ClipScissorRectangle(const maIntRect& rect, const maIntRect& parentRect)
{
	maIntRect newRect;
	newRect.Reset();
	for (int i = 0; i < 4; ++i)
	{
		const maIntVec2 clippedVertex = parentRect.ClampPointInRectangle(rect.GetVertex(i));
		newRect.AddVertex(clippedVertex);
	}
	return newRect;
}

maIntRect IUIControl::GetClientScissorRectangle(int depth, const RenderContextAbstract& context) const
{
	maIntRect clientRect = GetClientRectangle();
	if (m_clipTransform)
		clientRect = TransformScissorRectangle(clientRect, context.transformStack[depth]);

	if (!m_parent || !m_parent->m_clipChilds)
	{
		return clientRect;
	}

	const maIntRect parentRect = m_parent->GetClientScissorRectangle(depth - 1, context);
	return ClipScissorRectangle(clientRect, parentRect);
}

IEqFont* IUIControl::GetFont() const
{
	if(!m_font.font)
	{
		if( m_parent )
			return m_parent->GetFont();
		else
			return equi::Manager->GetDefaultFont();
	}

	return m_font.font;
}

void IUIControl::GetCalcFontStyle(FontStyleParam& style) const
{
	style.styleFlag |= TEXT_STYLE_SCISSOR | TEXT_STYLE_USE_TAGS | (m_font.monoSpace ? TEXT_STYLE_MONOSPACE : 0);

	switch (m_font.textCase)
	{
	case FontProps::UPPER_CASE:
		style.styleFlag |= TEXT_STYLE_UPPERCASE;
		break;
	case FontProps::LOWER_CASE:
		style.styleFlag |= TEXT_STYLE_LOWERCASE;
		break;
	}

	style.align = m_font.textAlignment;
	style.scale = m_font.fontScale * CalcScaling();
	style.textWeight = m_font.textWeight;
	style.shadowOffset = m_font.shadowOffset;
	style.shadowWeight = m_font.shadowWeight;

	style.shadowColor = m_font.shadowColor.xyz();
	style.shadowAlpha = m_font.shadowColor.w;

	if (style.shadowAlpha > 0.0f)
		style.styleFlag |= TEXT_STYLE_SHADOW;

	style.textColor = m_font.textColor;
}

#ifdef ENABLE_DEBUG_DRAWING
inline void DebugDrawRectangle(const maRect &rect, const ColorRGBA &color1, const ColorRGBA &color2, IGPURenderPassRecorder* rendPassRecorder)
{
	const maVec2 r0[] = { MAKE_QUAD(rect.leftTop.x, rect.leftTop.y,rect.leftTop.x, rect.rightBottom.y, -0.5f) };
	const maVec2 r1[] = { MAKE_QUAD(rect.rightBottom.x, rect.leftTop.y,rect.rightBottom.x, rect.rightBottom.y, -0.5f) };
	const maVec2 r2[] = { MAKE_QUAD(rect.leftTop.x, rect.rightBottom.y,rect.rightBottom.x, rect.rightBottom.y, -0.5f) };
	const maVec2 r3[] = { MAKE_QUAD(rect.leftTop.x, rect.leftTop.y,rect.rightBottom.x, rect.leftTop.y, -0.5f) };

	// draw all rectangles with just single draw call
	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh());
	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(g_matSystem->GetDefaultMaterial());

	MatSysDefaultRenderPass defaultRenderPass;
	defaultRenderPass.blendMode = SHADER_BLEND_TRANSLUCENT;

	meshBuilder.Begin(PRIM_TRIANGLE_STRIP);
		// put main rectangle
		meshBuilder.Color4fv(color1);
		meshBuilder.Quad2(rect.GetLeftBottom(), rect.GetRightBottom(), rect.GetLeftTop(), rect.GetRightTop());

		// put borders
		meshBuilder.Color4fv(color2);
		meshBuilder.Quad2(r0[0], r0[1], r0[2], r0[3]);
		meshBuilder.Quad2(r1[0], r1[1], r1[2], r1[3]);
		meshBuilder.Quad2(r2[0], r2[1], r2[2], r2[3]);
		meshBuilder.Quad2(r3[0], r3[1], r3[2], r3[3]);
	if (meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(rendPassRecorder, &defaultRenderPass));
}
#endif // ENABLE_DEBUG_DRAWING

void MeshAddSmoothPolygon(CMeshBuilder& meshBuilder, ArrayCRef<maVec2> points, ArrayCRef<maVec2> texCoords, const ColorRGBA& color)
{
	constexpr const int maxPoints = 8;
	constexpr const float edgeHalfWidth = 0.5f;
	constexpr const float alignedEdgeEpsilon = 0.05f;	// pixels
	constexpr const float maxCornerOffset = 2.0f;		// sharp corners

	const int numPoints = points.numElem();
	ASSERT(numPoints >= 3 && numPoints <= maxPoints);
	ASSERT(texCoords.numElem() == 0 || texCoords.numElem() == numPoints);

	maMat4 transform;
	g_matSystem->GetMatrix(MATRIXMODE_WORLD2, transform);

	const maVec2 rowX = transform.rows[0].xy();
	const maVec2 rowY = transform.rows[1].xy();
	const float det = rowX.x * rowY.y - rowX.y * rowY.x;

	maVec2 screenPoints[maxPoints];
	float area = 0.0f;
	for (int i = 0; i < numPoints; ++i)
		screenPoints[i] = maVec2(maDot(rowX, points[i]), maDot(rowY, points[i]));
	for (int i = 0; i < numPoints; ++i)
	{
		const maVec2& a = screenPoints[i];
		const maVec2& b = screenPoints[(i + 1) % numPoints];
		area += a.x * b.y - a.y * b.x;
	}

	// screen normals of the edges to the outside, the half width is zero for the edges along the pixels
	maVec2 normals[maxPoints];
	float widths[maxPoints];
	bool isSmooth = false;
	for (int i = 0; i < numPoints; ++i)
	{
		const maVec2 edge = screenPoints[(i + 1) % numPoints] - screenPoints[i];
		const float len = maLength(edge);
		const float invLen = len > F_EPS ? 1.0f / len : 0.0f;
		normals[i] = maVec2(edge.y, -edge.x) * (area > 0.0f ? invLen : -invLen);
		widths[i] = maMin(maAbs(edge.x), maAbs(edge.y)) > alignedEdgeEpsilon ? edgeHalfWidth : 0.0f;
		isSmooth = isSmooth || widths[i] > 0.0f;
	}
	isSmooth = isSmooth && maAbs(det) > F_EPS && equi_smoothEdges.GetBool();

	// from the corner of the polygon to the corner of the faded one, in the control space
	maVec2 offsets[maxPoints];
	for (int i = 0; i < numPoints; ++i)
	{
		offsets[i] = vec2_zero;
		if (!isSmooth)
			continue;

		const int prev = (i + numPoints - 1) % numPoints;
		const maVec2& n0 = normals[prev];
		const maVec2& n1 = normals[i];
		const float cross = n0.x * n1.y - n0.y * n1.x;
		if (maAbs(cross) < F_EPS)
			continue;

		const float invCross = 1.0f / cross;
		maVec2 offset = maVec2(widths[prev] * n1.y - widths[i] * n0.y, widths[i] * n0.x - widths[prev] * n1.x) * invCross;
		const float offsetLen = maLength(offset);
		if (offsetLen > maxCornerOffset)
			offset *= maxCornerOffset / offsetLen;

		const float invDet = 1.0f / det;
		offsets[i] = maVec2(rowY.y * offset.x - rowX.y * offset.y, rowX.x * offset.y - rowY.x * offset.x) * invDet;
	}

	auto addVertex = [&](int i, float side, float alpha) {
		if (texCoords.numElem())
			meshBuilder.TexCoord2fv(texCoords[i]);
		meshBuilder.Color4f(color.x, color.y, color.z, color.w * alpha);
		meshBuilder.Position2fv(points[i] + offsets[i] * side);
		meshBuilder.AdvanceVertexIndex();
	};

	// 0, 1, last, 2, last - 1 ...
	meshBuilder.AdvanceVertexIndex(0xffff);
	addVertex(0, -1.0f, 1.0f);
	for (int first = 1, last = numPoints - 1; first <= last; ++first, --last)
	{
		addVertex(first, -1.0f, 1.0f);
		if (first != last)
			addVertex(last, -1.0f, 1.0f);
	}

	if (!isSmooth)
		return;

	meshBuilder.AdvanceVertexIndex(0xffff);
	for (int i = 0; i <= numPoints; ++i)
	{
		addVertex(i % numPoints, -1.0f, 1.0f);
		addVertex(i % numPoints, 1.0f, 0.0f);
	}
}

void MeshAddSmoothRectangle(CMeshBuilder& meshBuilder, const maRect& rect, const maRect& uvRect, const ColorRGBA& color)
{
	const maVec2 points[] = { rect.GetLeftBottom(), rect.GetLeftTop(), rect.GetRightTop(), rect.GetRightBottom() };
	const maVec2 texCoords[] = { uvRect.GetLeftBottom(), uvRect.GetLeftTop(), uvRect.GetRightTop(), uvRect.GetRightBottom() };
	MeshAddSmoothPolygon(meshBuilder, ArrayCRef(points), ArrayCRef(texCoords), color);
}

// rendering function
void IUIControl::Render(int depth, RenderContextAbstract& context)
{
	if(!m_visible)
		return;

	IGPURenderPassRecorder* rendPassRecorder = context.rendPassRecorder;

	static const maIntRect defaultScissorRect(maIntVec2(COM_INT_MIN), maIntVec2(COM_INT_MAX));

	g_matSystem->SetFogInfo(FogInfo());			// disable fog

	// calculate absolute transformation using previous matrix
	maMat4 prevTransform = context.transformStack.back();

	// we apply scaling to our transform to match the units of the elements
	const maVec2 elementScale = CalcScaling();

	const maIntRect clientRectRender = GetClientRectangle();
	{
		const maVec2 clientRectCenter = clientRectRender.GetCenter();
		const maMat4 clientPosMat = maTranslate(clientRectCenter.x, clientRectCenter.y, 0.0f);
		maMat4 rotationScale = clientPosMat * maScale4(m_transform.scale.x, m_transform.scale.y, 1.0f) * maRotateZ4(maDeg2Rad(m_transform.rotation));

		// skew around the centre, applied first so rotation and scale act on the sheared shape.
		// screen Y points down, so a positive x skew moves rows above the centre to the right.
		if (m_transform.skew.x != 0.0f || m_transform.skew.y != 0.0f)
		{
			const float shearX = maTan(maDeg2Rad(m_transform.skew.x));
			const float shearY = maTan(maDeg2Rad(m_transform.skew.y));
			const maMat4 skewMat(
				1.0f,		-shearX,	0.0f,	0.0f,
				-shearY,	1.0f,		0.0f,	0.0f,
				0.0f,		0.0f,		1.0f,	0.0f,
				0.0f,		0.0f,		0.0f,	1.0f);
			rotationScale = rotationScale * skewMat;
		}

		rotationScale = rotationScale * !clientPosMat;

		const maMat4 localTransform = maTranslate(m_transform.translation.x * elementScale.x, m_transform.translation.y * elementScale.y, 0.0f) * rotationScale;
		const maMat4 newTransform = (prevTransform * localTransform);
		context.transformStack.append(newTransform);
	}

	maIntRect scissorRect = GetClientScissorRectangle(depth, context);

#ifdef ENABLE_DEBUG_DRAWING
	HOOK_TO_CVAR(equi_debug);
	if (equi_debug->GetInt() == -1 || equi_debug->GetInt() == depth)
	{
		rendPassRecorder->SetScissorRectangle(defaultScissorRect);
		g_matSystem->SetMatrix(MATRIXMODE_WORLD2, identity4);

		DebugDrawRectangle(scissorRect, ColorRGBA(1, 1, 0, 0.05), ColorRGBA(1, 0, 1, 0.8), rendPassRecorder);

		FontStyleParam params;
		debugoverlay->GetFont()->SetupRenderText(
			EqString::Format("%s x=%d y=%d w=%d h=%d (v=%d)", m_name.ToCString(), m_position.x, m_position.y, m_size.x, m_size.y, m_visible).ToCString(),
			clientRectRender.GetLeftBottom(), params, rendPassRecorder);
	}
#endif

	g_matSystem->SetMatrix(MATRIXMODE_WORLD2, context.transformStack.back());

	// FIXME: currently scissor is only needed for text
	// should we instead contain elements inside of parent scissor rectangle?
	rendPassRecorder->SetScissorRectangle(scissorRect);

	if( m_selfVisible )
	{
		// paint control itself
		DrawSelf(clientRectRender, rendPassRecorder);
	}
	RenderChilds(depth + 1, context);

	context.transformStack.popBack();
	g_matSystem->SetMatrix(MATRIXMODE_WORLD2, context.transformStack.back());

	// reset scissor after drawing equi
	if (depth <= 1)
		rendPassRecorder->SetScissorRectangle(defaultScissorRect);
}

void IUIControl::RenderChilds(int depth, RenderContextAbstract& context)
{
	// render all childs from last to first
	for (auto it = m_childs.last(); !it.atEnd(); --it)
		(*it)->Render(depth, context);
}

IUIControl* IUIControl::HitTest(const maIntVec2& point) const
{
	if(!m_visible)
		return nullptr;

	IUIControl* bestControl = const_cast<IUIControl*>(this);

	maIntRect clientRect = GetClientRectangle();

	if(!clientRect.Contains(point))
		return nullptr;

	for (IUIControl* child : m_childs)
	{
		IUIControl* hit = child->HitTest(point);

		if (hit)
		{
			bestControl = hit;
			break;
		}
	}

	return bestControl;
}

// returns child control
IUIControl* IUIControl::FindChild(const char* pszName)
{
	for (IUIControl* child : m_childs)
	{
		if (!CString::Compare(child->GetName(), pszName))
			return child;
	}

	return nullptr;
}

IUIControl* IUIControl::FindChildRecursive(const char* pszName)
{
	// find nearest child
	for (IUIControl* child : m_childs)
	{
		if (!CString::Compare(child->GetName(), pszName))
			return child;

		IUIControl* foundChild = child->FindChildRecursive(pszName);
		if (foundChild)
			return foundChild;
	}

	return nullptr;
}

IUIControl* IUIControl::Get(const char* pathToElem)
{
	IUIControl* currentElement = this;

	EqString& path = EqStringRef::GetTempString(pathToElem);
	char* iter = path.GetData();
	while (iter && *iter)
	{
		char* nextStart = (char*)strchr(iter, '.');
		if(nextStart)
			*nextStart = '\0';

		currentElement = currentElement->FindChild(iter);
		if (!currentElement)
			return nullptr;

		iter = nextStart ? nextStart + 1 : nullptr;
	}
	return currentElement == this ? nullptr : currentElement;
}

void IUIControl::ClearAll(bool destroy)
{
	ClearChilds(destroy);
	m_fontCollection.clear(destroy);
	m_eventCallbacks.clear(destroy);
}

void IUIControl::ForEachChild(const EqFunction<bool(IUIControl* child)>& childFunc)
{
	for (IUIControl* child : m_childs)
	{
		if (!childFunc(child))
			break;
	}
}

void IUIControl::ClearChilds(bool destroy)
{
	for (IUIControl* child : m_childs)
	{
		child->m_parent = nullptr;

		if (destroy)
			delete child;
	}

	m_childs.clear();
}

void IUIControl::AddChild(IUIControl* pControl)
{
	if(!pControl->m_childs.getCount())
		pControl->m_font = m_font;

	m_childs.prepend(pControl);
	pControl->m_parent = this;
}

void IUIControl::RemoveChild(IUIControl* pControl, bool destroy)
{
	auto it = m_childs.findBack(pControl);
	if (it.atEnd())
		return;

	(*it)->m_parent = nullptr;

	if (destroy)
		delete (*it);

	m_childs.remove(it);
}

int IUIControl::CommandCb(IUIControl* control, const EvtHandler& event, void* userData)
{
	if (UICMD_ARGC == 0)
		return 1;

	if (!UICMD_ARGV(0).CompareCaseIns("hideparent"))
	{
		if (control->m_parent)
			control->m_parent->Hide();
	}
	else if (!UICMD_ARGV(0).CompareCaseIns("engine"))
	{
		// execute console commands
		g_consoleCommands->SetCommandBuffer(UICMD_ARGV(1));
		g_consoleCommands->ExecuteCommandBuffer();
		g_consoleCommands->ClearCommandBuffer();
	}
	else if (!UICMD_ARGV(0).CompareCaseIns("showpanel"))
	{
		// show panel
		equi::Panel* panel = equi::Manager->FindPanel(UICMD_ARGV(1));
		if(panel)
			panel->Show();
	}
	else if (!UICMD_ARGV(0).CompareCaseIns("hidepanel"))
	{
		// hide panel
		equi::Panel* panel = equi::Manager->FindPanel(UICMD_ARGV(1));
		if (panel)
			panel->Hide();
	}

	// TODO: findChild/hideChild etc

	return 1;
}

int	IUIControl::AddEventHandler(const char* pszName, EvtCallback&& cb)
{
	EvtHandler& evt = m_eventCallbacks.append();
	evt.uid = StringId24(pszName, true);
	evt.name = pszName;
	evt.callback = std::move(cb);

	return evt.uid;
}

void IUIControl::RemoveEventHandler(int handlerId)
{
	for (int i = 0; i < m_eventCallbacks.numElem(); i++)
	{
		if (m_eventCallbacks[i].uid == handlerId)
		{
			m_eventCallbacks.fastRemoveIndex(i);
			break;
		}
	}
}

void IUIControl::RemoveEventHandlers(const char* name)
{
	for (int i = 0; i < m_eventCallbacks.numElem(); i++)
	{
		if (!m_eventCallbacks[i].name.CompareCaseIns(name))
		{
			m_eventCallbacks.removeIndex(i--);
		}
	}
}

int IUIControl::RaiseEvent(const char* name, void* userData)
{
	int result = -1;
	for (const EvtHandler& handler : m_eventCallbacks)
	{
		if (handler.name.CompareCaseIns(name))
			continue;

		result = handler.callback(this, handler, userData);
		break;
	}

	return result;
}

int IUIControl::RaiseEventUid(int uid, void* userData)
{
	int result = -1;
	for (const EvtHandler& handler : m_eventCallbacks)
	{
		if (handler.uid != uid)
			continue;

		result = handler.callback(this, handler, userData);
		break;
	}

	return result;
}

};
