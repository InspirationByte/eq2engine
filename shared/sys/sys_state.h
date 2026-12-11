//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Application State handlers
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "ds/event.h"

constexpr int APP_STATE_NONE = 0;

class CAppStateBase;
class CHostViewport;
using StateFrameEvent = Event<void(const float deltaTime)>;
using StatePreUpdateEvent = StateFrameEvent;
using StatePostUpdateEvent = StateFrameEvent;
using StateEnterEvent = Event<void(CAppStateBase* oldState, CAppStateBase* newState)>;
using StateLeaveEvent = Event<void(CAppStateBase* oldState, CAppStateBase* newState)>;

//--------------------------------------------------------------------------------
// game state handler
//--------------------------------------------------------------------------------

class CAppStateBase
{
public:
	virtual ~CAppStateBase() = default;

	virtual int		GetType() const = 0;

	// when changed to this state
	// @from - used to transfer data
	virtual void	OnEnter( CAppStateBase* from ) {}

	// when the state changes to something
	// @to - used to transfer data
	virtual void	OnLeave( CAppStateBase* to ) {}

	// called before update and update events
	virtual void	PreUpdate(float fDt) {};

	// when 'false' returned the next state goes on
	virtual bool	Update( float fDt ) = 0;

	// records the frame from the data its Update prepared, called after Update.
	// Reads no game logic or script state: it is meant to run apart from the next Update.
	virtual void	Render() {}

	// the frame may be presented on the render thread while the next Update runs (sys_renderThread).
	// Update then calls g_pHost->BeginRender before it records any rendering
	virtual bool	UsesRenderThread() const { return false; }

	virtual void	HandleKeyPress( int key, bool down ) {}
	virtual void	HandleTextInput( const char* utfText ) {}
	virtual void	HandleMouseClick( int x, int y, int buttons, bool down ) {}
	virtual void	HandleMouseMove( int x, int y, float deltaX, float deltaY ) {}
	virtual void	HandleMouseWheel( int x,int y,int scroll ) {}

	virtual void	HandleJoyAxis( short axis, short value ) {}

	virtual void	GetMouseCursorProperties(bool& visible, bool& centered) {visible = false; centered = false;}
	virtual float	GetTimescale() const { return 1.0f; }

	// when viewport is visible, mouse and keyboard input goes to the state in viewport coordinates
	virtual CHostViewport*	GetViewport() { return nullptr; }

	void			SetNextState(CAppStateBase* state, bool force = false)	{m_nextState = state;m_forceNextState = force;}
	CAppStateBase*	GetNextState(bool* force = nullptr) const					{if(force)*force = m_forceNextState; return m_nextState;}

private:
	CAppStateBase*	m_nextState{ nullptr };
	bool			m_forceNextState{ false };
};

//--------------------------------------------------------------------------------

namespace eqAppStateMng
{
	extern StateFrameEvent		g_onBeginFrame;
	extern StateFrameEvent		g_onEndFrame;

	extern StatePreUpdateEvent	g_onPreUpdateState;
	extern StatePostUpdateEvent	g_onPostUpdateState;
	extern StateEnterEvent		g_onEnterState;
	extern StateLeaveEvent		g_onLeaveState;

	

	const char*			GetAppNameTitle();

	// runs after the file system is initialized, before the host (window, renderer, app states);
	// returns false to exit with exitCode without them (a command line mode)
	bool				AppStartup(int& exitCode);

	bool				InitAppStates();
	void				ShutdownAppStates();

	CAppStateBase*		GetAppStateByType(int stateType);

	// forces the current state
	void				SetCurrentState(CAppStateBase* state, bool force = false);

	void				ChangeState(CAppStateBase* state);

	// returns the current state
	CAppStateBase*		GetCurrentState();

	// returns the current state type
	int					GetCurrentStateType();
	void				SetCurrentStateType(int stateType);

	int					GetNextStateType();
	CAppStateBase*		GetNextState();

	void				ChangeStateType(int stateType);

	void				ScheduleNextState(CAppStateBase* state);
	void				ScheduleNextStateType(int stateType);

	// updates and manages the states
	bool				UpdateStates(float fDt);
	void				RenderStates();
	void				GetStateMouseCursorProperties(bool& visible, bool& centered);

	bool				IsPauseAllowed();

	void				SignalPause();
};

//---------------------------------------------------------------------------------
