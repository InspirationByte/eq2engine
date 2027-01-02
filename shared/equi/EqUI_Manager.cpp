//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Eq UI manager
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ConCommand.h"
#include "core/ConVar.h"
#include "core/IFileSystem.h"
#include "utils/KeyValues.h"

#include "EqUI_Manager.h"
#include "font/IFontCache.h"
#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/IDynamicMesh.h"

//-----
// include all needed elements here
#include "EqUI_Panel.h"

DECLARE_CMD(ui_showpanel, nullptr, CV_CHEAT)
{
	if(CMD_ARGC == 0)
		return;

	equi::Panel* pPanel = equi::Manager->FindPanel( CMD_ARGV(0) );

	if( pPanel )
		pPanel->Show();
	else
		MsgWarning("No such panel '%s'\n", CMD_ARGV(0).ToCString());
}

DECLARE_CMD(ui_hidepanel, nullptr, CV_CHEAT)
{
	if(CMD_ARGC == 0)
		return;

	equi::Panel* pPanel = equi::Manager->FindPanel( CMD_ARGV(0) );

	if( pPanel )
		pPanel->Hide();
	else
		MsgWarning("No such panel '%s'\n", CMD_ARGV(0).ToCString());
}

DECLARE_CMD(ui_listpanels, nullptr, CV_CHEAT)
{
	equi::Manager->DumpPanelsToConsole();
}

DECLARE_CVAR(equi_debug, "0", nullptr, 0);

namespace equi
{

CUIManager::~CUIManager()
{
	Shutdown();
}

void CUIManager::Init()
{
	EQUI_REGISTER_CONTROL(panel);
	EQUI_REGISTER_CONTROL(label);
	EQUI_REGISTER_CONTROL(button);
	EQUI_REGISTER_CONTROL(image);
	EQUI_REGISTER_CONTROL(mask);
	EQUI_REGISTER_CONTROL(progressBar);

	EQUI_REGISTER_CONTROL(HudElement);
	EQUI_REGISTER_CONTROL(Container);

	m_rootPanel = (Panel*)CreateElement("Panel");
	m_rootPanel->SetName("equi_root");
	m_rootPanel->SetSelfVisible(false);
	m_rootPanel->Show();

	m_defaultFont = g_fontCache->GetFont("default", 22);
}

void CUIManager::Shutdown()
{
	// all childs will be cleaned up
	SAFE_DELETE(m_rootPanel);
	m_panels.clear(true);

	for (OffscreenPanel& offscreenPanel : m_offscreenPanels)
		delete offscreenPanel.panel;
	m_offscreenPanels.clear(true);
}

bool CUIManager::LoadLayoutFile(const char* fileName, KVSection& outSec) const
{
	if (m_layoutFileLoader)
		return m_layoutFileLoader(fileName, outSec);

	return KV_LoadFromFile(fileName, SP_MOD, outSec);
}

void CUIManager::GetControlClassNames(Array<EqStringRef>& outNames) const
{
	for (const Factory& factory : m_controlFactory)
		outNames.append(factory.name);
}

Panel* CUIManager::GetRootPanel() const
{
	return m_rootPanel;
}

// the element loader
void CUIManager::RegisterFactory(const char* name, const char* className, ControlFactoryFn factory)
{
	for(int i = 0; i < m_controlFactory.numElem(); i++)
	{
		if(!CString::CompareCaseIns(m_controlFactory[i].name, name))
		{
			ASSERT_FAIL("UI factory '%s' was already registered!", name);
			return;
		}
	}

	Factory& fac = m_controlFactory.append();
	fac.factory = factory;
	fac.name = name;
	fac.className = className;
}

IUIControl* CUIManager::CreateByClassname(const char* className) const
{
	for (const Factory& fac : m_controlFactory)
	{
		if (!CString::Compare(fac.className, className))
			return (*fac.factory)();
	}

	return nullptr;
}

// the element loader
IUIControl* CUIManager::CreateElement( const char* type ) const
{
	for(const Factory& fac : m_controlFactory)
	{
		if(!CString::CompareCaseIns(fac.name, type))
			return (*fac.factory)();
	}

	ASSERT_FAIL("Unknown UI element type '%s'", type);

	return nullptr;
}

void CUIManager::AddPanel(Panel* panel)
{
	{
		const int idx = arrayFindIndexF(m_panels, [panel](const Panel* addedPanel) {
			return CString::CompareCaseIns(addedPanel->GetName(), panel->GetName()) == 0;
		});
		if (idx != -1)
		{
			ASSERT_FAIL("Panel with name %s is already added to UI manager", panel->GetName());
			return;
		}
	}

	{
		const int idx = arrayFindIndex(m_panels, panel);
		if (idx != -1)
		{
			ASSERT_FAIL("Panel name %s was already added to root of UI manager", panel->GetName());
			return;
		}
	}

	m_panels.append( panel );
	m_rootPanel->AddChild(panel);
}

void CUIManager::AddOffscreenPanel(Panel* panel, const char* textureName, const maIntVec2& textureSize)
{
	ASSERT_MSG(arrayFindIndex(m_panels, panel) == -1, "Panel %s was already added to root of UI manager", panel->GetName());

	// materials may keep the texture of the destroyed panel
	ITexturePtr texture = g_renderAPI->FindTexture(textureName);
	if (texture)
	{
		if (!(texture->GetFlags() & TEXFLAG_RENDERTARGET))
		{
			ASSERT_FAIL("Texture %s of panel %s is not a render target", textureName, panel->GetName());
			return;
		}
		g_renderAPI->ResizeRenderTarget(texture, { textureSize.x, textureSize.y, 1 });
	}
	else
	{
		texture = g_renderAPI->CreateRenderTarget(
			Builder<TextureDesc>()
			.Name(textureName)
			.Size(textureSize.x, textureSize.y)
			.Format(FORMAT_RGBA8)
			.Sampler(SamplerStateParams(TEXFILTER_LINEAR, TEXADDRESS_CLAMP))
			.End()
		);
	}

	panel->SetPosition(0);
	panel->SetSize(textureSize);
	m_offscreenPanels.append({ panel, texture });
}

void CUIManager::DestroyPanel( Panel* panel )
{
	if(!panel)
		return;

	const int offscreenPanelIdx = arrayFindIndexF(m_offscreenPanels, [panel](const OffscreenPanel& offscreenPanel) {
		return offscreenPanel.panel == panel;
	});
	if (offscreenPanelIdx != -1)
	{
		m_offscreenPanels.removeIndex(offscreenPanelIdx);
		delete panel;
		return;
	}

	if(m_rootPanel)
		m_rootPanel->RemoveChild(panel, false);
	m_panels.fastRemove(panel);

	delete panel;
}

Panel* CUIManager::FindPanel( const char* pszPanelName ) const
{
	const int idx = arrayFindIndexF(m_panels, [pszPanelName](Panel* panel){
		return panel->m_name.Length() > 0 && !panel->m_name.CompareCaseIns(pszPanelName);
	});

	if (idx == -1)
		return nullptr;

	return m_panels[idx];
}

void CUIManager::BringToTop( Panel* panel )
{
	auto it = m_rootPanel->m_childs.findFront(panel);
	if(!it.atEnd())
		m_rootPanel->m_childs.moveToFront(it);
}

Panel* CUIManager::GetTopPanel() const
{
	auto it = m_rootPanel->m_childs.begin();
	if (it.atEnd())
		return nullptr;
	return static_cast<Panel*>(*it);
}

void CUIManager::DumpPanelsToConsole() const
{
	MsgInfo("Available UI panels/windows:\n");

	for(int i = 0; i < m_panels.numElem(); i++)
	{
		Panel* panel = m_panels[i];
		Msg("[%d] %s (%s)\n", i, panel->GetName(), panel->IsVisible() ? "visible" : "hidden");
	}
}

void CUIManager::SetViewFrame(const maIntRect& rect)
{
	m_viewFrameRect = rect;
}

const maIntRect& CUIManager::GetViewFrame() const
{
	return m_viewFrameRect;
}

maIntVec2 CUIManager::GetScreenSize() const
{
	return m_viewFrameRect.GetSize();
}

void CUIManager::SetFocus( IUIControl* focusTo )
{
	m_keyboardFocus = focusTo;
}

IUIControl* CUIManager::GetFocus() const
{
	return m_keyboardFocus;
}

IUIControl* CUIManager::GetMouseOver() const
{
	return m_mouseOver;
}

bool CUIManager::IsWindowsVisible() const
{
	for(const Panel* panel : m_panels)
	{
		if(panel->IsVisible() && panel->m_windowControls)
			return true;
	}

	return false;
}

void CUIManager::RenderOffscreenPanels()
{
	if (!m_offscreenPanels.numElem())
		return;

	PROF_EVENT("EqUI render offscreen panels");

	maMat4 prevProj, prevView, prevWorld, prevWorld2;
	g_matSystem->GetMatrix(MATRIXMODE_PROJECTION, prevProj);
	g_matSystem->GetMatrix(MATRIXMODE_VIEW, prevView);
	g_matSystem->GetMatrix(MATRIXMODE_WORLD, prevWorld);
	g_matSystem->GetMatrix(MATRIXMODE_WORLD2, prevWorld2);

	for (const OffscreenPanel& offscreenPanel : m_offscreenPanels)
	{
		if (!offscreenPanel.texture || !offscreenPanel.panel->IsVisible())
			continue;

		g_matSystem->Setup2D(offscreenPanel.texture->GetWidth(), offscreenPanel.texture->GetHeight());

		IGPURenderPassRecorderPtr rendPassRecorder = g_renderAPI->BeginRenderPass(
			Builder<RenderPassDesc>()
			.ColorTarget(offscreenPanel.texture, true)
			.End()
		);
		ControlRenderContext ctrlRenderContext{ rendPassRecorder };
		offscreenPanel.panel->Render(1, ctrlRenderContext);
		g_matSystem->QueueCommandBuffer(rendPassRecorder->End());
	}

	g_matSystem->SetMatrix(MATRIXMODE_PROJECTION, prevProj);
	g_matSystem->SetMatrix(MATRIXMODE_VIEW, prevView);
	g_matSystem->SetMatrix(MATRIXMODE_WORLD, prevWorld);
	g_matSystem->SetMatrix(MATRIXMODE_WORLD2, prevWorld2);
}

void CUIManager::Render(ITexture* colorTarget)
{
	RenderOffscreenPanels();

	if (!m_rootPanel || !colorTarget)
		return;

	PROF_EVENT("EqUI render");

	IGPURenderPassRecorderPtr rendPassRecorder = g_renderAPI->BeginRenderPass(
		Builder<RenderPassDesc>()
		.ColorTarget(colorTarget)
		.End()
	);
	rendPassRecorder->DbgPushGroup("EqUI");

	for(Panel* panel : m_panels)
	{
		if (!panel->m_screenOverlay)
			continue;
		panel->SetPosition(0);
		panel->SetSize(m_viewFrameRect.GetSize());
	}

	// begin from the render panel
	m_rootPanel->SetRectangle( m_viewFrameRect );
	m_rootPanel->ResetSizeDiffs();

	ControlRenderContext ctrlRenderContext{ rendPassRecorder };
	m_rootPanel->Render(1, ctrlRenderContext);
	rendPassRecorder->DbgPopGroup();

	g_matSystem->QueueCommandBuffer(rendPassRecorder->End());
}

Panel* CUIManager::GetPanelByElement(IUIControl* control) const
{
	IUIControl* firstCtrl = control;
	while(firstCtrl && arrayFindIndex(m_panels, (Panel*)firstCtrl) == -1)
	{
		firstCtrl = firstCtrl->GetParent();
	}

	return (Panel*)firstCtrl;
}

bool CUIManager::ProcessMouseEvents(float x, float y, int nMouseButtons, int flags)
{
	if(!IsWindowsVisible())
		return false;

	const maIntVec2 mousePos(x,y);

	IUIControl* oldMouseOver = m_mouseOver;
	m_mouseOver = m_rootPanel->HitTest(mousePos);

	if(nMouseButtons & 1)
	{
		if(flags & UI_EVENT_UP)
			m_keyboardFocus = m_mouseOver;

		// also set panel focus
		Panel* panel = GetPanelByElement(m_mouseOver);
		BringToTop( panel );
	}

	if(oldMouseOver != m_mouseOver)
	{
		if(oldMouseOver)
			oldMouseOver->ProcessMouseEvents(x, y, 0, UI_EVENT_MOUSE_OUT | UI_EVENT_MOUSE_MOVE);

		if(m_mouseOver)
			m_mouseOver->ProcessMouseEvents(x, y, 0, UI_EVENT_MOUSE_IN | UI_EVENT_MOUSE_MOVE);
	}

	const bool changeFocus = !(flags & UI_EVENT_MOUSE_MOVE);
	if( changeFocus ) // focus only when mouse is not moved
	{
		if(m_mouseOver == m_rootPanel) // remove focus if we clicked on root panel
			m_keyboardFocus = nullptr;
		else
			m_keyboardFocus = m_mouseOver;
	}

	bool result = false;
	if( m_mouseOver )
		result = m_mouseOver->ProcessMouseEvents(mousePos, mousePos - m_mousePos, nMouseButtons, flags);

	m_mousePos = mousePos;

	return result;
}

bool CUIManager::ProcessKeyboardEvents(int nKeyButtons, int flags)
{
	if(!IsWindowsVisible())
		return false;

	if(!m_keyboardFocus)
		return false;

	if(!m_keyboardFocus->IsVisible())
		return false;

	return m_keyboardFocus->ProcessKeyboardEvents(nKeyButtons, flags);
}

CStaticAutoPtr<CUIManager> Manager;


};
