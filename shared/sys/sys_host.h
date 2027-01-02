//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Drivers system and modules
//////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef KeyPress
#undef KeyPress
#endif

#include "ds/function.h"

class IEqFont;
class ConCommand;
class CGameSystemJob;
class SyncJob;

struct SysVideoMode
{
	int		displayId;
	uint	bitsPerPixel;
	int		width;
	int		height;
	int		refreshRate;
};

class CGameHost
{
public:
	enum
	{
		QUIT_NOTQUITTING = 0,
		QUIT_TODESKTOP,
		QUIT_RESTART
	};

	bool				LoadModules();
	bool				InitSystems();
	void				ShutdownSystems();

	bool				Frame();

	bool				IsPauseAllowed() const;
	void				SignalPause();

	void				OnWindowResize(int width, int height);
	void				OnFocusChanged(bool inFocus);

	EQWNDHANDLE			GetWindowHandle() const { return m_window; }

	bool				IsWindowed() const;
	void				SetFullscreenMode(bool screenSize);
	void				SetWindowedMode();
	void				ApplyVideoMode();
	void				ToggleFullscreen();

	void				GetVideoModes(Array<SysVideoMode>& displayModes) const;
	int					GetRefreshRate() const;		// of the display with the window, 0 when unknown

	//---------------------------------
	// INPUT
	//---------------------------------

	void				RequestTextInput();
	void				ReleaseTextInput();
	bool				IsTextInputShown() const;

	void				ProcessKeyChar( const char* utfChar );
	void				Key_Event( int key, bool down );
	void				Mouse_Event( float x, float y, int buttons, bool down );
	void				MouseMove_Event( int x, int y, int dx, int dy );
	void				MouseWheel_Event(int x, int y, int hscroll, int vscroll);

	void				JoyAxis_Event( short axis, short value );
	void				JoyButton_Event( short button, bool down);

	void				TouchMotion_Event( float x, float y, int finger );
	void				Touch_Event( float x, float y, int finger, bool down );

	void				SetCursorPosition(int x, int y);
	bool				IsCursorVisible() const;	// false when it is kept at the center

	//---------------------------------

	void				SetWindowTitle(const char* windowTitle);

	double				GetFrameTime() const {return m_accumTime;}

	const maIntVec2&	GetWindowSize() const {return m_winSize;}
	IEqFont*			GetDefaultFont() const {return m_defaultFont;}

	int					GetQuitState() const {return m_quitState;}

	//---------------------------------
	// RENDER THREAD
	//---------------------------------

	// starts the frame of the material system, waits for the render thread first.
	// A state that uses the render thread calls it at its snapshot point, the host calls it before Render
	void				BeginRender();

	// waits until the render thread presents the previous frame
	void				WaitForRender();

	// runs work on the render thread before the commands queued after this call,
	// or at once when the frame does not use the render thread
	void				QueueRenderWork(EqFunction<void()>&& work);

// static

	static void			HostQuitToDesktop();
	static void 		HostExitCmd(const ConCommand* cmd, ArrayCRef<EqStringRef> args);

protected:

	void				UpdateCursorState();
	void				SetCursorShow(bool bShow);
	void				ApplyWindowTitle();

	void				BeginScene();
	void				EndScene();

	bool				FilterTime( double fDt );

	maIntVec2			m_winSize{ 0 };
	maIntVec2			m_mousePos{ 0 };
	maIntVec2			m_prevMousePos{ 0 };
	maVec2			m_mouseDelta{ 0.0f };

	EqString			m_windowTitle;
	EQWNDHANDLE			m_window{ nullptr };

	IEqFont*			m_defaultFont{ nullptr };

	CEqTimer			m_timer;
	double				m_accumTime{ 0.0 };
	double				m_frameTimeError{ 0.0 };	// real time minus the frame time made even
	uint32				m_frameNmb{ 0 };

	int					m_quitState{ QUIT_NOTQUITTING };

	bool				m_skipMouseMove{ false };
	bool				m_cursorCentered{ false };
	bool				m_wantsToggleFullscreen{ false };
	bool				m_renderBegun{ false };
	bool				m_useRenderThread{ false };
};

extern CStaticAutoPtr<CGameHost> g_pHost;
extern SyncJob* g_beginSceneJob;
extern SyncJob* g_endSceneJob;