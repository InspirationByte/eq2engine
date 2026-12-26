//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - Equilibrium Graphics File viewer on sysLib
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IEqParallelJobs.h"
#include "core/ICommandLine.h"
#include "core/ConVar.h"
#include "core/IConsoleCommands.h"

#ifdef PLAT_WIN
#include <Windows.h>
#endif

#include "sys/sys_host.h"
#include "imgui_backend/imgui_host.h"
#include "studio/StudioCache.h"
#include "egf/ScriptBatch.h"
#include "egfman2_physics.h"

#include "egfman2_filedialog.h"
#include "egfman2_viewer.h"
#include "egfman2_impostor.h"

#define EGFMAN2_WINDOW_TITLE	"EGFMan2 - Entity Geometry File viewer"
#define EGFMAN2_USER_CFG		"cfg/egfman2.cfg"

extern ConVar user_cfg;

namespace eqAppStateMng
{
static CAppStateBase* s_appStates[APP_STATE_COUNT] = { nullptr };

const char* GetAppNameTitle()
{
	return EGFMAN2_WINDOW_TITLE;
}

// egfMan2 <script.esc | script.asc | directory> [<...>] [-outputDir <dir>] compiles the scripts like
// egfCa and animCa and exits without the viewer
bool AppStartup(int& exitCode)
{
	Array<EqString> scripts(PP_SL);
	EGFCollectScriptBatch(nullptr, scripts);
	if (scripts.isEmpty())
		return true;

#ifdef PLAT_WIN
	// a windowed application has no console: without redirected output print to the console it was started from
	if (_fileno(stdout) < 0 && AttachConsole(ATTACH_PARENT_PROCESS))
	{
		freopen("CONOUT$", "w", stdout);
		freopen("CONOUT$", "w", stderr);
	}
#endif

	exitCode = EGFCompileScriptBatch(scripts) ? 1 : 0;
	return false;
}

CAppStateBase* GetAppStateByType(int stateType)
{
	return s_appStates[stateType];
}

bool InitAppStates()
{
	// don't overwrite game user configuration on exit
	if (g_cmdLine->Find("-user_cfg") == -1)
		user_cfg.SetValue(EGFMAN2_USER_CFG);

	g_imGuiHost->EnableScale();

	// the window starts maximized by default, the user configuration (executed after) overrides it
	g_consoleCommands->AppendToCommandBuffer("vid_maximized 1\n");
	g_consoleCommands->ExecuteCommandBuffer();

	s_appStates[APP_STATE_VIEWER] = g_stateViewer;

	PhysicsLibInit();
	g_studioCache->Init(g_parallelJobs->GetJobMng(JOBMNG_BACKGROUND));

	FileDialogInit();

	g_imGuiHost->AddDebugHandler("EGFMan2", [](bool& visible) {
		g_stateViewer->DrawUI(visible);
	});

	eqAppStateMng::SetCurrentStateType(APP_STATE_VIEWER);

	return true;
}

void ShutdownAppStates()
{
	for (int i = 0; i < APP_STATE_COUNT; ++i)
		s_appStates[i] = nullptr;

	g_imGuiHost->RemoveDebugHandler("EGFMan2");

	// render targets and materials, before the material system is gone
	g_impostorBaker.Shutdown();
	FileDialogShutdown();

	g_studioCache->Shutdown();
	PhysicsLibShutdown();
	g_parallelJobs->Shutdown();
}

bool IsPauseAllowed()
{
	return false;
}

void SignalPause()
{
}

}
