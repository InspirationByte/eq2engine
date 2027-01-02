//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Eq UI manager
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "equi_defs.h"
#include "IEqUI_Control.h"
#include "materialsystem1/renderers/ITexture.h"

class IEqFont;
class IMaterial;
class IGPURenderPassRecorder;

namespace equi
{
class Panel;

using ControlFactoryFn = IUIControl* (*)();
using ControlClassnameFn = const char* (*)();
using LayoutFileLoaderFn = EqFunction<bool(const char* fileName, KVSection& outSec)>;

class CUIManager
{
public:
	~CUIManager();
	CUIManager() = default;

	void				Init();
	void				Shutdown();

	Panel*				GetRootPanel() const;

	// the element loader; name is used in layout files, className is the one from EQUI_CLASS
	void				RegisterFactory(const char* name, const char* className, ControlFactoryFn factory);

	// creates by the class name, works also when the factory name differs from it
	template<typename T>
	T*					Create();

	// creates by the factory name
	IUIControl*			CreateElement( const char* pszTypeName ) const;

	// names of registered control classes in registration order
	void				GetControlClassNames(Array<EqStringRef>& outNames) const;

	void				AddPanel( Panel* panel);

	// The panel is drawn to a render target instead of the screen, materials use it as "BaseTexture <textureName>".
	// The texture exists after this call, so load the materials later. Such panel has no input and is not
	// found by FindPanel; it is resized to the texture, so its children are scaled as on the screen.
	void				AddOffscreenPanel( Panel* panel, const char* textureName, const maIntVec2& textureSize );

	// also for panels of AddOffscreenPanel
	void				DestroyPanel( Panel* pPanel );
	Panel*				FindPanel( const char* pszPanelName ) const;

	void				BringToTop( Panel* panel );
	Panel*				GetTopPanel() const;

	void				SetViewFrame(const maIntRect& rect);
	const maIntRect&	GetViewFrame() const;

	maIntVec2			GetScreenSize() const;

	void				SetFocus( IUIControl* focusTo );
	IUIControl*			GetFocus() const;
	IUIControl*			GetMouseOver() const;

	bool				IsWindowsVisible() const;

	// renders to the backbuffer when target is not set
	void				Render(ITexture* colorTarget);

	bool				ProcessMouseEvents(float x, float y, int nMouseButtons, int flags);
	bool				ProcessKeyboardEvents(int nKeyButtons, int flags);

	void				DumpPanelsToConsole() const;

	// loads layout file included with 'child file', the loader replaces the file system when set (used by the editor)
	bool				LoadLayoutFile(const char* fileName, KVSection& outSec) const;
	void				SetLayoutFileLoader(const LayoutFileLoaderFn& loader) { m_layoutFileLoader = loader; }

	IEqFont*			GetDefaultFont() const {return m_defaultFont;}

private:

	struct Factory
	{
		const char*			name;
		const char*			className;
		ControlFactoryFn	factory;
	};

	struct OffscreenPanel
	{
		Panel*				panel;
		ITexturePtr			texture;
	};

	void				RenderOffscreenPanels();

	Panel*				GetPanelByElement(IUIControl* control) const;
	IUIControl*			CreateByClassname(const char* className) const;

	Array<Factory>		m_controlFactory{ PP_SL };
	IEqFont*			m_defaultFont{ nullptr };

	Panel*				m_rootPanel{ nullptr };
	Array<Panel*>		m_panels{ PP_SL };
	Array<OffscreenPanel> m_offscreenPanels{ PP_SL };

	IUIControl*			m_keyboardFocus{ nullptr };
	IUIControl*			m_mouseOver{ nullptr };

	LayoutFileLoaderFn	m_layoutFileLoader;

	maIntRect		m_viewFrameRect{ 0, 0, 640, 480 };
	maIntVec2			m_mousePos{ 0 };
};

template<typename T>
inline T* CUIManager::Create()
{
	IUIControl* control = CreateByClassname(T::Classname());
	ASSERT_MSG(control, "Failed to create %s, check if that was registered using EQUI_REGISTER_CONTROL", T::Classname());
	return control ? control->As<T>() : nullptr;
}

extern CStaticAutoPtr<CUIManager> Manager;
};

#define EQUI_FACTORY(name) s_equi_##name##_f
#define EQUI_FACTORY_CLASSNAME(name) s_equi_##name##_c

#define EQUI_REGISTER_CONTROL(name)					extern equi::IUIControl* EQUI_FACTORY(name)();		extern const char* EQUI_FACTORY_CLASSNAME(name)();		equi::Manager->RegisterFactory(#name, EQUI_FACTORY_CLASSNAME(name)(), EQUI_FACTORY(name))

#ifdef _MSC_VER

#	define EQUI_CONTROL_DECLARATION(name)

#	define DECLARE_EQUI_CONTROL(name, classname) 		equi::IUIControl* EQUI_FACTORY(name)() {return PPNew equi::classname();} 		const char* EQUI_FACTORY_CLASSNAME(name)() {return equi::classname::Classname();}

#	define EQUI_REGISTER_CONTROL2(name) EQUI_REGISTER_CONTROL(name)

#else	// let's not get doomed by GCC thingy
#	define EQUI_CONTROL_DECLARATION(name) 		namespace equi {			equi::IUIControl* EQUI_FACTORY(name)(); 			const char* EQUI_FACTORY_CLASSNAME(name)(); 		}

#	define DECLARE_EQUI_CONTROL(name, classname) 		namespace equi{			equi::IUIControl* EQUI_FACTORY(name)() {return PPNew equi::classname();} 			const char* EQUI_FACTORY_CLASSNAME(name)() {return equi::classname::Classname();} 		}

#	define EQUI_REGISTER_CONTROL2(name) 		equi::Manager->RegisterFactory(#name, equi::EQUI_FACTORY_CLASSNAME(name)(), equi::EQUI_FACTORY(name))

#endif // _MSC_VER
