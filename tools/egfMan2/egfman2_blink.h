//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - BLINK: Blender sends the source files of the open script
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "blink/BlinkServer.h"
#include "network/rpc/RPCProtocol.h"

struct EGFManScript;

// The BLINK server of egfMan2 with the egf protocol (docs/blink_overview.md): Blender asks for the
// open script and sends its source files as if they were exported, the script keeps them in memory
// until it is saved. Started by egfman_blink on egfman_blinkPort.
class CEGFManBlink
{
public:
	// a source file is received and kept by the script, the preview is compiled again
	using SourceCb = EqFunction<void(const char* fileName)>;

	CEGFManBlink(EGFManScript& script);

	void				SetSourceCallback(SourceCb callback) { m_sourceCb = callback; }

	// starts the server when egfman_blink is on and it does not run
	void				Start();
	void				Stop();
	void				Restart();

	// from the main thread, every frame
	void				Update();

	// the open script is another one or closed, or its received files are saved: egf.ScriptChanged
	// to the client
	void				ScriptChanged();

	const CBlinkServer&	GetServer() const { return m_server; }

	// the BLINK menu of the menu bar: the server state, start, the port, restart
	void				DrawMenu();

	// the BLINK item of the status bar, a click opens the same controls
	void				DrawStatus();

private:
	void				WriteScriptInfo(KVSection& out) const;
	void				DrawControls();

	CBlinkServer		m_server{ "egfMan2", "1" };
	RPCProtocol			m_egf{ "egf", 1 };
	EGFManScript&		m_script;
	SourceCb			m_sourceCb;
	int					m_portEdit{ -1 };	// the Listen port field, -1: egfman_blinkPort
};
