//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: System and module loader
//////////////////////////////////////////////////////////////////////////////////

#include <SDL.h>
#include <SDL_syswm.h>
#include <SDL_vulkan.h>
#undef far
#undef near

#include "core/core_common.h"
#include "core/IDkCore.h"
#include "core/IConsoleCommands.h"
#include "core/ICommandLine.h"
#include "core/IEqCPUServices.h"
#include "core/IEqParallelJobs.h"
#include "core/IFileSystem.h"
#include "core/ILocalize.h"
#include "core/ConCommand.h"
#include "core/ConVar.h"

#include "imaging/ImageLoader.h"

#include "imgui_backend/imgui_host.h"
#include "render/IDebugOverlay.h"
#include "render/EdgeAA.h"

#include "sys_host.h"
#include "sys_state.h"
#include "sys_viewport.h"
#include "sys_in_console.h"
#include "sys_in_joystick.h"
#include "sys_version.h"
#include "sys_window.h"
#include "cfgloader.h"

#include "font/IFontCache.h"
#include "equi/EqUI_Manager.h"
#include "input/InputCommandBinder.h"

#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/ITextureLoader.h"

#define DEFAULT_CONFIG_PATH			"cfg/config_default.cfg"
#define DEFAULT_USERCONFIG_PATH		"cfg/user.cfg"

DECLARE_CVAR_G(user_cfg, DEFAULT_USERCONFIG_PATH, "User configuration file location", CV_PROTECTED);

DECLARE_CMD(exec_user_cfg, "Executes user configuration file (from cvar 'cfg_user' value)", 0)
{
	MsgInfo("* Executing user configuration file '%s'\n", user_cfg.GetString());
	g_consoleCommands->ParseFileToCommandBuffer( user_cfg.GetString() );
}

DECLARE_CMD(toggleconsole, nullptr, CV_INVISIBLE) {}	// dummy console command

DECLARE_CMD_FN_RENAME(cmd_exit, "exit", CGameHost::HostExitCmd, "Cl`oses current instance of engine", 0);
DECLARE_CMD_FN_RENAME(cmd_quit, "quit", CGameHost::HostExitCmd, "Closes current instance of engine", 0);
DECLARE_CMD_FN_RENAME(cmd_quti, "quti", CGameHost::HostExitCmd, "This made for keyboard writing errors", 0);

DECLARE_CVAR(r_antialiasing, "0", "Multisample antialiasing", CV_ARCHIVE);
DECLARE_CVAR(r_showFPS, "0", "Show the framerate", CV_ARCHIVE);
DECLARE_CVAR(r_showFPSGraph, "0", "Show the framerate graph", CV_ARCHIVE);

DECLARE_CVAR(r_overdraw, "0", "Show the number of drawn layers, the hidden ones too: red - 11, yellow - 32, white - 64 and more", CV_CHEAT);
DECLARE_CVAR(r_wireframe, "0", "Enables wireframe rendering", CV_CHEAT);

DECLARE_CVAR(vid_bpp, "32", "Screen bits per pixel", CV_ARCHIVE);

DECLARE_CVAR_CLAMP(sys_maxfps, "0", 0.0f, 300.0f, "Frame rate limit", CV_ARCHIVE);
DECLARE_CVAR(sys_timescale, "1.0", "Frame time scale factor", CV_CHEAT);
DECLARE_CVAR(sys_renderThread, "1", "Present the frame on the render thread while the next frame updates, when the state allows it", CV_ARCHIVE);

DECLARE_CVAR(m_sensitivity, "1.0", "mouse sensitivity", CV_ARCHIVE);
DECLARE_CVAR(m_clicks_to_touch, "0", "Convert mouse clicks to touch input", CV_ARCHIVE);
DECLARE_CVAR(m_invert, 0, "Mouse inversion enabled?", CV_ARCHIVE);

DECLARE_CMD(sys_set_fullscreen, nullptr, 0)
{
	g_pHost->SetFullscreenMode(true);
}

DECLARE_CMD(sys_set_windowed, nullptr, 0)
{
	g_pHost->SetWindowedMode();
}

DECLARE_CMD(sys_vmode_list, nullptr, 0)
{
	Array<SysVideoMode> vmodes(PP_SL);
	g_pHost->GetVideoModes(vmodes);

	for(int i = 0; i < vmodes.numElem(); i++)
	{
		Msg("display: %d %d bpp %d x %d @ %dHz\n",
			vmodes[i].displayId,
			vmodes[i].bitsPerPixel, vmodes[i].width, vmodes[i].height, vmodes[i].refreshRate);
	}
}

DECLARE_CVAR(screenshot_JpegQuality, "92", "JPEG Quality", CV_ARCHIVE);

static EqString requestScreenshotName;

DECLARE_CMD(screenshot, "Save screenshot", 0)
{
	if (g_matSystem == nullptr)
		return;

	// pick the best filename
	if (CMD_ARGC == 0)
	{
		int i = 0;
		do
		{
			g_fileSystem->MakeDir("screenshots", SP_ROOT);
			EqString path(EqString::Format("screenshots/screenshot_%04d.jpg", i));

			if (g_fileSystem->FileExist(path.ToCString(), SP_ROOT))
				continue;

			requestScreenshotName = path;
			break;
		} while (i++ < 9999);
	}
	else
	{
		requestScreenshotName = CMD_ARGV(0) + ".jpg";
	}
}

class ScreenshotSaveJob : public IParallelJob
{
public:
	ScreenshotSaveJob(CImagePtr image, IFileStreamPtr filePtr)
		: IParallelJob("ScreenshotSaveJob")
		, m_image(image)
		, m_filePtr(filePtr)
	{
	}
private:
	void Execute() override;

	CImagePtr	m_image;
	IFileStreamPtr	m_filePtr;
};

void ScreenshotSaveJob::Execute()
{
	if (m_image->SaveJPEG(m_filePtr, screenshot_JpegQuality.GetInt()))
		MsgInfo("Saved screenshot to '%s'\n", m_filePtr->GetName());
	else
		MsgError("Failed to save screenshot\n");
}

// a frame on the render thread has no world in the backbuffer yet, the next frame is drawn inline and saved
static void sysHostSaveScreenshot(bool useRenderThread)
{
	if (!requestScreenshotName.Length() || useRenderThread)
		return;

	g_matSystem->SubmitQueuedCommands();

	CImagePtr img = CRefPtr_new(CImage);
	if (!g_matSystem->CaptureScreenshot(img.Ref()))
		return;

	IFileStreamPtr saveJpegFile = g_fileSystem->Open(requestScreenshotName, FS_OPEN_WRITE, SP_ROOT);
	requestScreenshotName.Empty();
	if (!saveJpegFile)
	{
		MsgError("Failed to create screenshot file\n");
		return;
	}

	ScreenshotSaveJob* screenshotJob = PPNew ScreenshotSaveJob(img, saveJpegFile);
	screenshotJob->DeleteOnFinish();
	g_parallelJobs->GetJobMng()->InitStartJob(screenshotJob);
}

static void sysInitUserCfg()
{
	const int userCfgIdx = g_cmdLine->Find("-user_cfg");
	if (userCfgIdx != -1)
	{
		EqString cfgFileName(g_cmdLine->GetArgumentsOf(userCfgIdx));
		user_cfg.SetValue(cfgFileName.TrimChar('\"').ToCString());
	}

	// execute configuration files and command line after all libraries are loaded.
	g_consoleCommands->ClearCommandBuffer();
	g_consoleCommands->ParseFileToCommandBuffer(DEFAULT_CONFIG_PATH);
	g_consoleCommands->ExecuteCommandBuffer();

	// in case of game FS is packed
	// create configuration directory
	g_fileSystem->MakeDir("cfg", SP_MOD);
}

DECLARE_INTERNAL_SHADERS();

// TODO: Move this to GUI
enum CursorCode
{
	dc_user,
	dc_none,
	dc_arrow,
	dc_ibeam,
	dc_hourglass,
	dc_crosshair,
	dc_up,
	dc_sizenwse,
	dc_sizenesw,
	dc_sizewe,
	dc_sizens,
	dc_sizeall,
	dc_no,
	dc_hand,
	dc_last,
};

static EQCURSOR s_defaultCursor[20];

CStaticAutoPtr<CGameHost> g_pHost;

// runs the work given to QueueRenderWork, submits the commands queued after it and presents the frame
class CHostRenderThread : public Threading::CEqThread
{
public:
	EqFunction<void()>			work;
	Array<IGPUCommandBufferPtr>	tailCmdBuffers{ PP_SL };

protected:
	int Run() override
	{
		PROF_EVENT("Host Render Thread");
		if (work)
		{
			work();
			work = nullptr;
		}
		g_matSystem->QueueCommandBuffers(tailCmdBuffers);
		tailCmdBuffers.clear();

		g_matSystem->EndFrame();
		return 0;
	}
};
static CHostRenderThread s_hostRenderThread;
CStaticAutoPtr<CRenderFullScreenEdgeAA> g_fullScreenEdgeAA;

static void r_aa_changed(ConVar* cvar, const char* oldValue)
{
	g_fullScreenEdgeAA->SetMode(static_cast<EEdgeAAMode>(cvar->GetInt()));
}

DECLARE_CVAR_CLAMP_CHANGE(r_aa, "2", r_aa_changed, 0, 2, "Anti-aliasing mode. 0 - off, 1 - FXAA, 2 - SMAA", CV_ARCHIVE);

static OSModule*	g_matsysmodule = nullptr;
IMaterialSystem*	g_matSystem = nullptr;
IShaderAPI*			g_renderAPI = nullptr;

// visible viewport of the current state
static CHostViewport* sysHostGetStateViewport()
{
	CAppStateBase* state = eqAppStateMng::GetCurrentState();
	CHostViewport* viewport = state ? state->GetViewport() : nullptr;
	return (viewport && viewport->IsVisible()) ? viewport : nullptr;
}

// pressed inside viewport buttons send input to the state until released
static bool sysHostViewportMouseButtonInput(CHostViewport* viewport, const maIntVec2& windowPos, int buttons, bool down)
{
	if (!down)
	{
		const bool captured = viewport->IsMouseCaptured();
		viewport->SetMouseButtonCaptured(buttons, false);
		return captured;
	}

	if (!viewport->IsMouseCaptured() && !viewport->IsMouseOver(windowPos))
		return false;

	viewport->SetMouseButtonCaptured(buttons, true);
	return true;
}

static bool sysHostViewportMouseInput(CHostViewport* viewport, const maIntVec2& windowPos)
{
	return viewport->IsMouseCaptured() || viewport->IsMouseOver(windowPos);
}

void CGameHost::HostQuitToDesktop()
{
	g_pHost->m_quitState = CGameHost::QUIT_TODESKTOP;
}

void CGameHost::HostExitCmd(CONCOMMAND_ARGUMENTS)
{
	HostQuitToDesktop();
}

bool CGameHost::LoadModules()
{
	// first, load matsystem module
	EqString loadErr;
	g_matsysmodule = g_eqCore->OpenModule("eqMatSystem", &loadErr);

	if(!g_matsysmodule)
	{
		ErrorMsg("FATAL ERROR! Can't load eqMatSystem - %s", loadErr.ToCString());
		return false;
	}

	g_matSystem = g_eqCore->GetInterface<IMaterialSystem>();
	if(!g_matSystem)
	{
		ErrorMsg("ERROR! Couldn't get interface of eqMatSystem!");
		return false;
	}

	g_matSystem->LoadShaderLibrary("eqBaseShaders");

	return true;
}

void CGameHost::SetWindowTitle(const char* windowTitle)
{
	m_windowTitle = windowTitle;
	ApplyWindowTitle();
}

void CGameHost::ApplyWindowTitle()
{
	// non-retail title shows the renderer, so it is applied after the material system is initialized
	if (!m_window || !g_renderAPI)
		return;

#ifdef _RETAIL
	SDL_SetWindowTitle(m_window, m_windowTitle);
#else
	SDL_SetWindowTitle(m_window, EqString::Format(
		"%s | %s | " COMPILE_CONFIGURATION " (" COMPILE_PLATFORM ") | build %d (" COMPILE_DATE ")",
		m_windowTitle.ToCString(), g_renderAPI->GetRendererName(), BUILD_NUMBER_ENGINE));
#endif
}

bool CGameHost::IsWindowed() const
{
	return (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) == 0;
}

void CGameHost::SetFullscreenMode(bool screenSize)
{
	WaitForRender();

	if (screenSize)
	{
		int adjustedWide;
		int adjustedTall;
		SDL_GetWindowSize(m_window, &adjustedWide, &adjustedTall);

		Msg("Set %dx%d mode (fullscreen)\n", adjustedWide, adjustedTall);

		OnWindowResize(adjustedWide, adjustedTall);

		if (!g_matSystem->IsInitialized() || g_matSystem->SetWindowed(false))
		{
			SDL_SetWindowFullscreen(m_window, SDL_WINDOW_FULLSCREEN_DESKTOP);
		}
	}
	else
	{
		int adjustedWide = 800;
		int adjustedTall = 600;
		bool fullscreen = false;
		int screen = 0;
		sysHostGetWindowProperties(fullscreen, screen, adjustedWide, adjustedTall);

		OnWindowResize(adjustedWide, adjustedTall);

		if (!g_matSystem->IsInitialized() || g_matSystem->SetWindowed(false))
		{
			Msg("Set %dx%d mode (fullscreen)\n", adjustedWide, adjustedTall);

			SDL_SetWindowFullscreen(m_window, SDL_WINDOW_FULLSCREEN);
			SDL_SetWindowSize(m_window, adjustedWide, adjustedTall);
		}
	}
}

void CGameHost::SetWindowedMode()
{
	WaitForRender();

	const int adjustedPosX = SDL_WINDOWPOS_CENTERED;
	const int adjustedPosY = SDL_WINDOWPOS_CENTERED;
	int adjustedWide = 800;
	int adjustedTall = 600;
	bool fullscreen = false;
	int screen = 0;
	sysHostGetWindowProperties(fullscreen, screen, adjustedWide, adjustedTall);

	// maximized window (vid_maximized) keeps its size: resizing it leaves the window maximized but not filling the screen
	const bool maximized = (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MAXIMIZED) != 0;
	if (maximized)
		SDL_GetWindowSize(m_window, &adjustedWide, &adjustedTall);

	OnWindowResize(adjustedWide, adjustedTall);
	if (!g_matSystem->IsInitialized() || g_matSystem->SetWindowed(true))
	{
		Msg("Set %dx%d mode (windowed)\n", adjustedWide, adjustedTall);

		SDL_SetWindowFullscreen(m_window, 0);
		if (!maximized)
		{
			SDL_SetWindowSize(m_window, adjustedWide, adjustedTall);
			SDL_SetWindowPosition(m_window, adjustedPosX, adjustedPosY);
		}
	}
}

void CGameHost::ToggleFullscreen()
{
	m_wantsToggleFullscreen = true;
}

void CGameHost::ApplyVideoMode()
{
	WaitForRender();

#ifndef PLAT_ANDROID
	int adjustedWide = 800;
	int adjustedTall = 600;
	bool fullscreen = false;
	int screen = 0;
	sysHostGetWindowProperties(fullscreen, screen, adjustedWide, adjustedTall);

	if(fullscreen)
		SetFullscreenMode(false);
	else
		SetWindowedMode();
#endif
}

void CGameHost::GetVideoModes(Array<SysVideoMode>& displayModes) const
{
#ifdef PLAT_ANDROID
	displayModes.append(SysVideoMode{ 0, 16, 1024, 768, 60 });
#else
	int dispCount = SDL_GetNumVideoDisplays();
	for (int dispIdx = 0; dispIdx <= dispCount; dispIdx++)
	{
		int modeCount = SDL_GetNumDisplayModes(dispIdx);
		for (int modeIdx = 0; modeIdx <= modeCount; modeIdx++)
		{
			SDL_DisplayMode dispMode = { SDL_PIXELFORMAT_UNKNOWN, 0, 0, 0, 0 };

			if (SDL_GetDisplayMode(dispIdx, modeIdx, &dispMode) == 0)
				displayModes.append(SysVideoMode{dispIdx, SDL_BITSPERPIXEL(dispMode.format), dispMode.w, dispMode.h, dispMode.refresh_rate});
		}
	}
#endif
}

struct HostRenderWindowInfoSDL : RenderWindowInfo
{
	void* GetWindowInfo(RenderWindowInfo::Attribute attrib, void* arg) const;
	void* CreateVulkanSurface(RenderWindowInfo::Attribute attrib, void* arg) const;
};

void* HostRenderWindowInfoSDL::CreateVulkanSurface(RenderWindowInfo::Attribute attrib, void* arg) const
{
	SDL_Window* window = reinterpret_cast<SDL_Window*>(userData);
	if(attrib == RenderWindowInfo::SURFACE)
	{
		VkSurfaceKHR surface = nullptr;
		if(!SDL_Vulkan_CreateSurface( window, (VkInstance)arg, &surface ))
		{
			MsgError( "SDL_Vulkan_CreateSurface failed: %s\n", SDL_GetError() );
			return nullptr;
		}
		return surface;
	}
	else if(attrib == RenderWindowInfo::EXTENSIONS)
	{
		uint32_t sdlCount = 0;
		static Array<const char*> sdlInstanceExtensions(PP_SL);

		SDL_Vulkan_GetInstanceExtensions( window, &sdlCount, nullptr );
		sdlInstanceExtensions.setNum( sdlCount );
		SDL_Vulkan_GetInstanceExtensions( window, &sdlCount, sdlInstanceExtensions.ptr() );

		return &sdlInstanceExtensions;
	}
	ASSERT_FAIL("Unsupported attribute %d", attrib);
	return nullptr;
}

void* HostRenderWindowInfoSDL::GetWindowInfo(RenderWindowInfo::Attribute attrib, void* arg) const
{
	// set window info
	SDL_Window* window = reinterpret_cast<SDL_Window*>(userData);
	SDL_SysWMinfo winfo;
	SDL_VERSION(&winfo.version); // initialize info structure with SDL version info
	if( !SDL_GetWindowWMInfo(window, &winfo) )
	{
		MsgError("SDL_GetWindowWMInfo failed %s\n\tWindow handle: %p", SDL_GetError(), window);
		return nullptr;
	}

	switch(winfo.subsystem)
	{
#if PLAT_LINUX
		case SDL_SYSWM_X11:
			switch(attrib)
			{
				case RenderWindowInfo::WINDOW:
					return (void*)winfo.info.x11.window;
				case RenderWindowInfo::DISPLAY:
					return (void*)winfo.info.x11.display;
			}
		case SDL_SYSWM_WAYLAND:
			switch(attrib)
			{
				case RenderWindowInfo::WINDOW:
					return (void*)winfo.info.wl.egl_window;
				case RenderWindowInfo::DISPLAY:
					return (void*)winfo.info.wl.display;
				case RenderWindowInfo::SURFACE:
					return (void*)winfo.info.wl.surface;
				case RenderWindowInfo::TOPLEVEL:
					return (void*)winfo.info.wl.xdg_toplevel;
			}
#endif // PLAT_LINUX
#if PLAT_ANDROID
		case SDL_SYSWM_ANDROID:
			switch(attrib)
			{
				case RenderWindowInfo::WINDOW:
					return (void*)winfo.info.android.window;
				case RenderWindowInfo::DISPLAY:
					return nullptr; // EGL_DEFAULT_DISPLAY
			}
#endif // PLAT_ANDROID
#if PLAT_WIN
		case SDL_SYSWM_WINDOWS:
			switch(attrib)
			{
				case RenderWindowInfo::WINDOW:
					return (void*)winfo.info.win.window;
				case RenderWindowInfo::DISPLAY:
					return (void*)winfo.info.win.hdc;
				case RenderWindowInfo::TOPLEVEL:
					return (void*)winfo.info.win.hinstance;
			}
#endif // PLAT_WIN
		default:
			ASSERT_FAIL("Unsupported window type %d or attribute %d", winfo.subsystem, attrib);
	}

	return nullptr;
}

bool CGameHost::InitSystems()
{
	SetWindowTitle(eqAppStateMng::GetAppNameTitle());

	s_defaultCursor[dc_none] = nullptr;
	s_defaultCursor[dc_arrow] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
	s_defaultCursor[dc_ibeam] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_IBEAM);
	s_defaultCursor[dc_hourglass] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
	s_defaultCursor[dc_crosshair] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_CROSSHAIR);
	s_defaultCursor[dc_up] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAITARROW);
	s_defaultCursor[dc_sizenwse] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZENWSE);
	s_defaultCursor[dc_sizenesw] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZENESW);
	s_defaultCursor[dc_sizewe] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZEWE);
	s_defaultCursor[dc_sizens] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZENS);
	s_defaultCursor[dc_sizeall] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZEALL);
	s_defaultCursor[dc_no] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NO);
	s_defaultCursor[dc_hand] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND);
	SDL_SetCursor(s_defaultCursor[dc_arrow]);

	g_parallelJobs->Init();

	if (!LoadModules())
		return false;

	// the frame goes before the loading jobs. The main thread has the priority of the render threads it wakes,
	// a thread with a higher one would take its core
	Threading::SetCurrentThreadPriority(Threading::TP_ABOVE_NORMAL);
	s_hostRenderThread.StartWorkerThread("HostRenderThread", Threading::TP_ABOVE_NORMAL);

	// init game states and proceed
	if (!eqAppStateMng::InitAppStates())
		return false;

	sysInitUserCfg();

	m_window = sysHostCreateWindow();
	ApplyVideoMode();

	g_cmdLine->ExecuteCommandLine();

	{	
		// set window info
		SDL_SysWMinfo winfo;
		SDL_VERSION(&winfo.version); // initialize info structure with SDL version info

		if (!SDL_GetWindowWMInfo(m_window, &winfo))
		{
			MsgError("SDL_GetWindowWMInfo failed %s\n\tWindow handle: %p", SDL_GetError(), m_window);
			ErrorMsg("Can't get SDL window WM info!\n");
			return false;
		}

		MaterialsInitSettings matSystemCfg;
		
		RenderWindowInfo sdlWinInfo;
		sdlWinInfo.getFunc = (RenderWindowInfo::GetterFunc)&HostRenderWindowInfoSDL::CreateVulkanSurface;
		sdlWinInfo.userData = m_window;
		sdlWinInfo.windowType = RHI_WINDOW_HANDLE_SDL;

		{
			ShaderAPIParams& rhiParams = matSystemCfg.shaderApiParams;

			int renderBPP = vid_bpp.GetInt();

			// Figure display format to use
			if (renderBPP == 32)
				rhiParams.screenFormat = FORMAT_RGB8;
			else if (renderBPP == 24)
				rhiParams.screenFormat = FORMAT_RGB8;
			else if (renderBPP == 16)
				rhiParams.screenFormat = FORMAT_RGB565;
			else
				rhiParams.screenFormat = FORMAT_RGB8;

			RenderWindowInfo& winInfo = rhiParams.windowInfo;
			winInfo.parent = &sdlWinInfo;
			winInfo.userData = m_window;
			winInfo.getFunc = (RenderWindowInfo::GetterFunc)&HostRenderWindowInfoSDL::GetWindowInfo;

			// needed for initialization
			switch (winfo.subsystem)
			{
			case SDL_SYSWM_X11:
				winInfo.windowType = RHI_WINDOW_HANDLE_NATIVE_X11;
				break;
			case SDL_SYSWM_WAYLAND:
				winInfo.windowType = RHI_WINDOW_HANDLE_NATIVE_WAYLAND;
				break;
			case SDL_SYSWM_ANDROID:
				winInfo.windowType = RHI_WINDOW_HANDLE_NATIVE_ANDROID;
				renderBPP = 16; // force 16 bit rendering on Android
				break;
			case SDL_SYSWM_WINDOWS:
				winInfo.windowType = RHI_WINDOW_HANDLE_NATIVE_WINDOWS;
				break;
			default:
				ASSERT_FAIL("Not supported window type - %d", winfo.subsystem);
			}
		}

		if (!g_matSystem->Init(matSystemCfg))
			return false;

		g_renderAPI = g_matSystem->GetShaderAPI();
	}

	if( !g_fontCache->Init() )
		return false;

	m_defaultFont = g_fontCache->GetFont("default", 0);

	g_localizer->Init();
	g_localizer->AddToken("GAME_VERSION", EqWString::Format(L"v%d (%ls %ls)", BUILD_NUMBER_ENGINE, L"" COMPILE_DATE, L"" COMPILE_TIME).ToCString());
	g_localizer->AddToken("BUILD_NUMBER", EqWString::Format(L"v%d", BUILD_NUMBER_ENGINE));
	g_localizer->AddToken("COMPILE_DATE", EqWString::Format(L"%ls", L"" COMPILE_DATE));
	g_localizer->AddToken("COMPILE_TIME", EqWString::Format(L"%ls", L"" COMPILE_TIME));

	debugoverlay->Init();
	g_imGuiHost->Init(m_window);
	equi::Manager->Init();
	g_inputCommandBinder->Init();
	g_consoleInput->Init();

	REGISTER_INTERNAL_SHADERS();
	g_fullScreenEdgeAA->Init(static_cast<EEdgeAAMode>(r_aa.GetInt()));

	ApplyWindowTitle();

	return true;
}

//--------------------------------------------------------------------------------------

void InputCommands_SDL(SDL_Event* event)
{
	static int lastX, lastY;

	switch(event->type)
	{
		case SDL_KEYUP:
		case SDL_KEYDOWN:
		{
			int nKey = event->key.keysym.scancode;

			static bool altState = false;
			if (nKey == SDL_SCANCODE_RALT)
			{
				altState = (event->key.type == SDL_KEYDOWN);
			}
			else if (nKey == SDL_SCANCODE_RETURN)
			{
				if (altState)
				{
					if (event->key.type == SDL_KEYDOWN)
					{
						g_pHost->ToggleFullscreen();
					}
					return;
				}
			}

			// do translation
			if (nKey == SDL_SCANCODE_RSHIFT)
				nKey = SDL_SCANCODE_LSHIFT;
			else if (nKey == SDL_SCANCODE_RCTRL)
				nKey = SDL_SCANCODE_LCTRL;
			else if (nKey == SDL_SCANCODE_RALT)
				nKey = SDL_SCANCODE_LALT;
			else if (nKey == SDL_SCANCODE_AC_BACK)
				nKey = SDL_SCANCODE_ESCAPE;

			g_pHost->Key_Event(nKey, (event->type == SDL_KEYUP) ? false : true);
			break;
		}
		case SDL_TEXTINPUT:
		{
			// FIXME: is it good?
			g_pHost->ProcessKeyChar( event->text.text );
			break;
		}
		case SDL_MOUSEMOTION:
		{
			const int x = event->motion.x;
			const int y = event->motion.y;
			const int dx = event->motion.xrel;
			const int dy = event->motion.yrel;

			g_pHost->MouseMove_Event(x, y, dx, dy);

			lastX = x;
			lastY = y;

			break;
		}
		case SDL_MOUSEBUTTONUP:
		case SDL_MOUSEBUTTONDOWN:
		{
			int x, y;
			x = event->button.x;
			y = event->button.y;

			int mouseButton = MOU_B1;

			if(event->button.button == 1)
				mouseButton = MOU_B1;
			else if(event->button.button == 2)
				mouseButton = MOU_B3;
			else if(event->button.button == 3)
				mouseButton = MOU_B2;
			else if(event->button.button == 4)
				mouseButton = MOU_B4;
			else if(event->button.button == 5)
				mouseButton = MOU_B5;

			g_pHost->Mouse_Event(x, y, mouseButton, (event->type == SDL_MOUSEBUTTONUP) ? false : true);

			break;
		}
		case SDL_FINGERMOTION:
		{
			g_pHost->TouchMotion_Event( event->tfinger.x,event->tfinger.y, event->tfinger.fingerId);
			break;
		}
		case SDL_FINGERUP:
		case SDL_FINGERDOWN:
		{
			g_pHost->Touch_Event( event->tfinger.x,event->tfinger.y, event->tfinger.fingerId, (event->type == SDL_FINGERUP) ? false : true);
			break;
		}
		case SDL_MOUSEWHEEL:
		{
			int x, y;
			x = event->wheel.x;
			y = event->wheel.y;

			g_pHost->MouseWheel_Event(lastX, lastY, x, y);

			break;
		}
		default:
		{
			CEqGameControllerSDL::ProcessInputEvent(event);
		}
	}
}

static DDGraphBucket s_fpsGraph("Frames per sec", ColorRGB(1, 1, 0), 80.0f);

void CGameHost::ShutdownSystems()
{
	Msg("---------  ShutdownSystems ---------\n");

	WaitForRender();
	s_hostRenderThread.StopThread();

	eqAppStateMng::ChangeState(nullptr);
	g_parallelJobs->Wait();

	WriteCfgFile( user_cfg.GetString(), true );

	eqAppStateMng::ShutdownAppStates();
	
	g_fullScreenEdgeAA->Shutdown();
	debugoverlay->Shutdown();
	g_imGuiHost->Shutdown();
	equi::Manager->Shutdown();
	g_fontCache->Shutdown();
	g_inputCommandBinder->Shutdown();
	g_consoleInput->Shutdown();
	g_matSystem->Shutdown();
	g_localizer->Shutdown();

	g_eqCore->UnregisterInterface<IMaterialSystem>();
	g_eqCore->UnregisterInterface<ITextureLoader>();
	g_eqCore->CloseModule( g_matsysmodule );

	g_parallelJobs->Shutdown();

	SDL_DestroyWindow(m_window);
}

int CGameHost::GetRefreshRate() const
{
	SDL_DisplayMode dispMode;
	if (SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(m_window), &dispMode) != 0)
		return 0;

	return dispMode.refresh_rate;
}

bool CGameHost::FilterTime( double dTime )
{
	HOOK_TO_CVAR(r_vSync);
	HOOK_TO_CVAR(r_vSyncInterval);

	constexpr double MIN_FPS = 0.01;
	constexpr double MAX_FPS = 10000.0;

	constexpr double MAX_FRAMETIME = 0.1;
	constexpr double MIN_FRAMETIME = 0.001;

	// Accumulate some time
	double frameTime = m_accumTime + dTime;

	// limit to minimal frame time
	frameTime = maMin(frameTime, MAX_FRAMETIME);
	m_accumTime = maMax(frameTime, MIN_FRAMETIME);

	double fps = sys_maxfps.GetFloat();

	const int vSyncInterval = r_vSyncInterval->GetInt();
	const int refreshRate = vSyncInterval > 0 ? GetRefreshRate() : 0;
	if (refreshRate > 0)
	{
		fps = (double)refreshRate / vSyncInterval;

		if (r_vSync->GetBool() && (vSyncInterval == 1 || g_renderAPI->GetCaps().presentIntervalSupport))
		{
			// the presentation holds the frame. Frames are shown at even intervals while the time between
			// their starts is not even, so a frame which is on time gets the time it is shown for
			constexpr double MAX_ERROR = 0.25;
			constexpr double ERROR_DECAY = 0.9;		// refresh rate is rounded

			const double shownTime = 1.0 / fps;
			const double error = m_accumTime + m_frameTimeError - shownTime;
			const bool onTime = fabs(error) < shownTime * MAX_ERROR;

			m_accumTime = onTime ? shownTime : maMax(m_accumTime + m_frameTimeError, MIN_FRAMETIME);
			m_frameTimeError = onTime ? error * ERROR_DECAY : 0.0;
			return true;
		}
	}

	if ( fps != 0 )
	{
		// Limit fps to withing tolerable range
		const double minframetime = 1.0 / maClamp(fps, MIN_FPS, MAX_FPS);
		if (frameTime < minframetime)
			return false;
	}

	return true;
}

void CGameHost::UpdateCursorState()
{
	bool cursorVisible = false;
	bool center = false;
	eqAppStateMng::GetStateMouseCursorProperties(cursorVisible, center);

	bool previousCenterState = m_cursorCentered;

	cursorVisible = cursorVisible || g_consoleInput->IsVisible() || equi::Manager->IsWindowsVisible();
	m_cursorCentered = center && !(g_consoleInput->IsVisible() || equi::Manager->IsWindowsVisible());

	SDL_SetRelativeMouseMode(m_cursorCentered ? SDL_TRUE : SDL_FALSE);

	if (previousCenterState = previousCenterState != m_cursorCentered)
	{
		CHostViewport* viewport = sysHostGetStateViewport();
		const maIntVec2 centerPos = viewport ? viewport->GetScreenRect().GetCenter() : m_winSize / 2;
		SDL_WarpMouseInWindow(m_window, centerPos.x, centerPos.y);
	}

	// update cursor visibility state
	SetCursorShow( cursorVisible );
}

bool CGameHost::IsCursorVisible() const
{
	return SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE && !m_cursorCentered;
}

void CGameHost::SetCursorPosition(int x, int y)
{
	// state uses viewport coordinates
	CHostViewport* viewport = sysHostGetStateViewport();
	const maIntVec2 windowPos = viewport ? viewport->ToWindow(maIntVec2(x, y)) : maIntVec2(x, y);

	SDL_WarpMouseInWindow(m_window, windowPos.x, windowPos.y);
	m_mousePos = windowPos;
}

void CGameHost::SetCursorShow(bool bShow)
{
	const bool state = SDL_ShowCursor(SDL_QUERY);
	if(state == bShow)
		return;

	if(bShow)
		SDL_SetCursor(s_defaultCursor[dc_arrow]);

	SDL_ShowCursor(bShow);
}

bool CGameHost::Frame()
{
	m_prevMousePos = m_mousePos;

	// Engine frames status
	static float accTime = 0.1f;
	static int fps = 0;
	static int nFrames = 0;
	if (accTime > 0.1f)
	{
		fps = (int) (nFrames / accTime + 0.5f);
		nFrames = 0;
		accTime = 0;
	}

	const double elapsedTime = m_timer.GetTime(true);
	accTime += elapsedTime;
	nFrames++;

	if (!FilterTime(elapsedTime))
		return false;

#ifdef PROFILE_ENABLE
	static char frameNmbStr[256];
	CString::PrintF(frameNmbStr, sizeof(frameNmbStr), "Host Frame %u", m_frameNmb);
#endif
	PROF_FRAME_BEGIN(frameNmbStr);

	eqAppStateMng::g_onBeginFrame(elapsedTime);

	const double gameFrameTime = m_accumTime;
	CEqGameControllerSDL::RepeatEvents(gameFrameTime);

	UpdateCursorState();

	//--------------------------------------------

	BeginScene();

	const double timescale = (eqAppStateMng::GetCurrentState() ? eqAppStateMng::GetCurrentState()->GetTimescale() : 1.0f);
	
	const float stateTimeStepDelta = gameFrameTime * timescale * sys_timescale.GetFloat();
	if(!eqAppStateMng::UpdateStates(stateTimeStepDelta))
	{
		EndScene();

		m_quitState = CGameHost::QUIT_TODESKTOP;
		return false;
	}

	// the state did not start the frame at its snapshot point
	BeginRender();
	eqAppStateMng::RenderStates();

	// EqUI, console and debug stuff should be drawn as normal in overdraw mode
	// this also resets matsystem from overdraw
	g_matSystem->GetConfiguration().overdrawMode = false;

	// EqUI, debug overlays and console are drawn in the state viewport
	const CHostViewport* viewport = sysHostGetStateViewport();
	const maIntVec2 viewportSize = viewport ? viewport->GetSize() : m_winSize;
	ITexturePtr viewColorTarget = viewport ? viewport->GetColorTarget() : g_matSystem->GetCurrentBackbuffer();

	equi::Manager->SetViewFrame(maIntRect(0, 0, viewportSize.x, viewportSize.y));
	equi::Manager->Render(viewColorTarget);

	// DO AA after we done scene and UI, if the application did not do it for the scene only
	const bool sceneAntiAliased = g_fullScreenEdgeAA->TakeSceneRendered();
	if(g_fullScreenEdgeAA->IsEnabled() && !viewport && !sceneAntiAliased)
	{
		g_matSystem->Setup2D(m_winSize.x, m_winSize.y);

		IGPUCommandRecorderPtr cmdRecorder = g_renderAPI->CreateCommandRecorder("FullScreenEdgeAA");
		cmdRecorder->DbgPushGroup("FullScreenEdgeAA");
		g_fullScreenEdgeAA->PreRender(cmdRecorder);

		{
			IGPURenderPassRecorderPtr rendPassRecorder = cmdRecorder->BeginRenderPass(
				Builder<RenderPassDesc>()
				.ColorTarget(g_matSystem->GetCurrentBackbuffer())
				.End()
			);
			g_fullScreenEdgeAA->Render(rendPassRecorder);
			rendPassRecorder->Complete();
		}

		cmdRecorder->DbgPopGroup();

		g_matSystem->QueueCommandBuffer(cmdRecorder->End());
	}

	// submit all command buffers queued inside UpdateStates
	// this is made to display Debug Overlays and, console input 
	// and ImGui in case of some command buffers were invalid.
	// The work given to the render thread goes before them
	if (!s_hostRenderThread.work)
		g_matSystem->SubmitQueuedCommandsAwaitable();

	debugoverlay->Text(maVec4(1, 1, 0, 1), "-----ENGINE STATISTICS-----");

	// Engine frames status
	static float gameAccTime = 0.1f;
	static int gamefps = 0;
	static int nGameFrames = 0;

	if (gameAccTime > 0.1f)
	{
		gamefps = (int) (nGameFrames / gameAccTime + 0.5f);
		nGameFrames = 0;
		gameAccTime = 0;
	}

	gameAccTime += gameFrameTime;
	nGameFrames++;

	// game fps graph
	if (r_showFPSGraph.GetBool())
	{
		debugoverlay->Graph_DrawBucket(&s_fpsGraph);
		if (gamefps > 40)
			s_fpsGraph.color = ColorRGB(0, 1, 0);
		else if (gamefps > 25)
			s_fpsGraph.color = ColorRGB(1, 1, 0);
		else
			s_fpsGraph.color = ColorRGB(1, 0, 0);

		s_fpsGraph.maxValue = sys_maxfps.GetFloat() <= 0 ? 1000 : sys_maxfps.GetFloat();

		debugoverlay->Graph_AddValue(&s_fpsGraph, gamefps);
	}

#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	{
		const ShaderAPIStats& stats = g_renderAPI->GetStats();
		size_t totalMem = PPMemGetUsage();

		debugoverlay->Text(color_white, "SYS FPS: %i", fps);
		debugoverlay->Text(color_white, "GAME FPS: %i (%.4f)", gamefps, gameFrameTime);
		debugoverlay->Text(color_white, "DRAWS/INDIRECT: %i/%i", stats.drawCount, stats.indirectDrawCount);
		debugoverlay->Text(color_white, "DISPATCHS/INDIRECT: %i/%i", stats.dispatchCount, stats.indirectDispatchCount);
		debugoverlay->Text(color_white, "UPDATE CNT BUFFER/TEXTURE : %i/%i", stats.bufferUpdateCount, stats.textureUpdateCount);
		debugoverlay->Text(color_white, "BIND GROUPS : %i", stats.bindGroups);
		debugoverlay->Text(color_white, "PIPELINES : %i", stats.pipelines);
		debugoverlay->Text(color_white, "MEM BUFFER : %.2f", stats.bufferMem / 1024.0f / 1024.0f);
		debugoverlay->Text(color_white, "MEM TEXTURE : %.2f", stats.textureMem / 1024.0f / 1024.0f);
		if (totalMem)
			debugoverlay->Text(color_white, "MEM SYS : %.2f", totalMem / 1024.0f / 1024.0f);

		ITexturePtr colorTarget = viewport ? viewColorTarget : g_matSystem->GetCurrentBackbuffer();
		ITexturePtr depthTarget = viewport ? viewport->GetDepthTarget() : g_matSystem->GetDefaultDepthBuffer();

		// the scene depth is scaled by r_renderScale, targets of a pass must have the same size
		if (depthTarget->GetWidth() != colorTarget->GetWidth() || depthTarget->GetHeight() != colorTarget->GetHeight())
			depthTarget = nullptr;

		debugoverlay->Draw(viewportSize.x, viewportSize.y, timescale * sys_timescale.GetFloat(), colorTarget, depthTarget);
	}
#endif // ENABLE_DEBUG_DRAWING_PROFILE

	g_matSystem->Setup2D(viewportSize.x, viewportSize.y);

	// save screenshots without ImGui/Console visible
	// viewport is in the backbuffer only after ImGui is drawn, so screenshot includes UI
	if (!viewport)
		sysHostSaveScreenshot(m_useRenderThread);

	{
		IGPURenderPassRecorderPtr rendPassRecorder = g_renderAPI->BeginRenderPass(
			Builder<RenderPassDesc>()
			.ColorTarget(viewColorTarget)
			.End()
		);
		rendPassRecorder->DbgPushGroup("Extra Overlays");

		if (r_showFPS.GetBool())
		{
			FontStyleParam params;
			params.styleFlag = TEXT_STYLE_SHADOW | TEXT_STYLE_FROM_CAP;
			params.textColor = ColorRGBA(1, 1, 1, 1);

			if (fps < 30)
				params.textColor = ColorRGBA(1, 0, 0, 1);
			else if (fps < 60)
				params.textColor = ColorRGBA(1, 0.8f, 0, 1);

			m_defaultFont->SetupRenderText(EqString::Format("SYS/GAME FPS: %d/%d", maMin(fps, 1000), gamefps), maVec2(15), params, rendPassRecorder);

			size_t totalMem = PPMemGetUsage();
			if (totalMem)
			{
				FontStyleParam memParams;
				memParams.styleFlag = TEXT_STYLE_SHADOW | TEXT_STYLE_FROM_CAP;
				m_defaultFont->SetupRenderText(EqString::Format("MEM: %.2f", (totalMem / 1024.0f) / 1024.0f), maVec2(15, 35), memParams, rendPassRecorder);
			}
		}

		g_inputCommandBinder->DebugDraw(viewportSize, rendPassRecorder);
		rendPassRecorder->DbgPopGroup();

		g_consoleInput->EndFrame(viewportSize.x, viewportSize.y, GetFrameTime(), rendPassRecorder);

		if (!viewport)
			g_imGuiHost->EndFrame(m_winSize.x, m_winSize.y, rendPassRecorder);

		g_matSystem->QueueCommandBuffer(rendPassRecorder->End());
	}

	// when viewport is drawn, ImGui draws the viewport target in the window
	// and it's done as separate pass
	if (viewport)
	{
		g_matSystem->Setup2D(m_winSize.x, m_winSize.y);

		IGPURenderPassRecorderPtr rendPassRecorder = g_renderAPI->BeginRenderPass(
			Builder<RenderPassDesc>()
			.ColorTarget(g_matSystem->GetCurrentBackbuffer())
			.End()
		);
		g_imGuiHost->EndFrame(m_winSize.x, m_winSize.y, rendPassRecorder);
		g_matSystem->QueueCommandBuffer(rendPassRecorder->End());

		sysHostSaveScreenshot(m_useRenderThread);
	}

	// End frame from render lib
	EndScene();

	if (m_wantsToggleFullscreen)
	{
		m_wantsToggleFullscreen = false;
		if (IsWindowed())
			SetFullscreenMode(true);
		else
			SetWindowedMode();
	}

	eqAppStateMng::g_onEndFrame(gameFrameTime);
	m_accumTime = 0.0f;

	PROF_FRAME_END(frameNmbStr);
	++m_frameNmb;

	return true;
}

bool CGameHost::IsPauseAllowed() const
{
	return eqAppStateMng::IsPauseAllowed();
}

void CGameHost::SignalPause()
{
	eqAppStateMng::SignalPause();
}

void CGameHost::OnWindowResize(int width, int height)
{
	WaitForRender();

	m_winSize.x = width;
	m_winSize.y = height;

	g_matSystem->SetDeviceBackbufferSize( width, height );
}

void CGameHost::OnFocusChanged(bool inFocus)
{
	WaitForRender();
	g_matSystem->SetDeviceFocused(inFocus);
}

void CGameHost::BeginScene()
{
	// a state change, a viewport or a screenshot draws the frame inline.
	// ImGui debug menus run in BeginFrame below, before Update, and may record rendering (EqUI scheme editor)
	const CAppStateBase* state = eqAppStateMng::GetCurrentState();
	const bool imGuiMenusShown = g_consoleInput->IsVisible() || g_imGuiHost->IsShown();
	m_useRenderThread = sys_renderThread.GetBool() && s_hostRenderThread.IsRunning()
		&& state && state->UsesRenderThread() && !eqAppStateMng::GetNextState()
		&& !sysHostGetStateViewport() && !requestScreenshotName.Length() && !imGuiMenusShown;

	if (!m_useRenderThread)
		BeginRender();

	g_consoleInput->BeginFrame();

	g_imGuiHost->BeginFrame(g_consoleInput->IsVisible());

	g_consoleInput->SetHostCursorActive(IsCursorVisible());
}

void CGameHost::EndScene()
{
	if (!m_renderBegun)
		return;

	m_renderBegun = false;
	if (m_useRenderThread)
	{
		// commands queued after QueueRenderWork go after its work
		g_matSystem->TakeQueuedCommands(s_hostRenderThread.tailCmdBuffers);
		s_hostRenderThread.SignalWork();
		return;
	}

	g_matSystem->EndFrame();
}

void CGameHost::BeginRender()
{
	if (m_renderBegun)
		return;

	WaitForRender();
	m_renderBegun = true;

	g_matSystem->BeginFrame(nullptr);

	MatSysRenderSettings& rendSettings = g_matSystem->GetConfiguration();
	rendSettings.wireframeMode = r_wireframe.GetBool();
	rendSettings.overdrawMode = r_overdraw.GetBool();
}

void CGameHost::WaitForRender()
{
	if (!s_hostRenderThread.IsRunning() || s_hostRenderThread.IsWorkDone())
		return;

	PROF_EVENT("Host Wait For Render");
	s_hostRenderThread.WaitForThread();
}

void CGameHost::QueueRenderWork(EqFunction<void()>&& work)
{
	if (!m_useRenderThread)
	{
		work();
		return;
	}

	ASSERT_MSG(m_renderBegun && !s_hostRenderThread.work, "QueueRenderWork outside of the frame or twice");

	// commands queued before it go first
	g_matSystem->SubmitQueuedCommandsAwaitable();
	s_hostRenderThread.work = std::move(work);
}

void CGameHost::RequestTextInput()
{
	SDL_StartTextInput();
}

void CGameHost::ReleaseTextInput()
{
	SDL_StopTextInput();
}

bool CGameHost::IsTextInputShown() const
{
	return SDL_IsTextInputActive();
}

// keys pressed in the state, a release while ImGui has the keyboard goes only to them
static bool s_stateKeysDown[SDL_NUM_SCANCODES];

static void sysHostStateKeyPress(int key, bool down)
{
	if (key >= 0 && key < SDL_NUM_SCANCODES)
		s_stateKeysDown[key] = down;

	if (eqAppStateMng::GetCurrentState())
		eqAppStateMng::GetCurrentState()->HandleKeyPress(key, down);
}

void CGameHost::Key_Event( int key, bool down )
{
	// checking for toggle console event
	if (down)
	{
		const InputBinding* binding = g_inputCommandBinder->FindBindingByCommand(&toggleconsole);
		if (binding && s_keyMapList[binding->keyIdx].keynum == key)
		{
			if (g_consoleInput->IsVisible() && g_consoleInput->IsShiftPressed())
				g_consoleInput->SetLogVisible(!g_consoleInput->IsLogVisible());
			else
				g_consoleInput->SetVisible(!g_consoleInput->IsVisible());
		}
	}

	g_imGuiHost->InputKeyPress(key, down);

	// console in the viewport takes keys while open
	CHostViewport* viewport = sysHostGetStateViewport();
	const bool viewportInput = viewport && (viewport->IsFocused() || g_consoleInput->IsVisible()) && !g_imGuiHost->IsTextInputActive();

	if (!viewportInput && g_imGuiHost->IsImGuiItemsInFocus())
	{
		if (!down)
		{
			g_consoleInput->KeyPress(key, down);

			// key could be pressed while viewport was focused, keys typed into ImGui are not released in the state
			if (viewport && key >= 0 && key < SDL_NUM_SCANCODES && s_stateKeysDown[key])
				sysHostStateKeyPress(key, down);
		}
		return;
	}

	if(g_consoleInput->KeyPress( key, down ))
		return;

	if( equi::Manager->ProcessKeyboardEvents(key, down ? equi::UI_EVENT_DOWN : equi::UI_EVENT_UP ) )
		return;

	sysHostStateKeyPress(key, down);
}

void CGameHost::Mouse_Event( float x, float y, int buttons, bool down )
{
	g_imGuiHost->InputMousePress(buttons, down);

	// console, EqUI and state are in the viewport
	CHostViewport* viewport = sysHostGetStateViewport();
	if (viewport)
	{
		if (!sysHostViewportMouseButtonInput(viewport, maIntVec2(x, y), buttons, down))
			return;

		const maIntVec2 viewportPos = viewport->ToViewport(maIntVec2(x, y));
		x = viewportPos.x;
		y = viewportPos.y;
	}
	else if (g_imGuiHost->IsImGuiItemsInFocus())
		return;

	if( g_consoleInput->MouseEvent( maVec2(x,y), buttons, down ) )
		return;

	const int equiMouseButtons = (buttons - MOU_B1) + 1;
	if( equi::Manager->ProcessMouseEvents( x, y, equiMouseButtons, down ? equi::UI_EVENT_DOWN : equi::UI_EVENT_UP) )
		return;

	const maIntVec2 viewSize = viewport ? viewport->GetSize() : m_winSize;
	if(m_clicks_to_touch.GetBool())
		Touch_Event( x/viewSize.x, y/viewSize.y, 0, down);

	if(eqAppStateMng::GetCurrentState())
		eqAppStateMng::GetCurrentState()->HandleMouseClick( x, y, buttons, down );
}

void CGameHost::MouseMove_Event(int x, int y, int dx, int dy)
{
	if(m_skipMouseMove)
	{
		m_skipMouseMove = false;
		return;
	}

	m_mousePos = maIntVec2(x,y);

	CHostViewport* viewport = sysHostGetStateViewport();
	if (viewport)
	{
		const maIntVec2 viewportPos = viewport->ToViewport(m_mousePos);
		x = viewportPos.x;
		y = viewportPos.y;
	}

	g_consoleInput->MousePos( maVec2(x, y) );

	if (viewport && !sysHostViewportMouseInput(viewport, m_mousePos))
		return;

	if( equi::Manager->ProcessMouseEvents(x, y, 0, equi::UI_EVENT_MOUSE_MOVE) )
		return;

	maVec3 delta(dx, dy, 0);
	delta.y *= (m_invert.GetBool() ? 1.0f : -1.0f);
	delta *= m_sensitivity.GetFloat();

	g_inputCommandBinder->OnVectorEvent(MOU_MOVE, delta);

	delta *= -0.05f;

	if(eqAppStateMng::GetCurrentState())
		eqAppStateMng::GetCurrentState()->HandleMouseMove(x, y, delta.x, delta.y);
}

void CGameHost::MouseWheel_Event(int x, int y, int hscroll, int vscroll)
{
	g_imGuiHost->InputMouseWheel(hscroll, vscroll);

	CHostViewport* viewport = sysHostGetStateViewport();
	if (viewport)
	{
		if (!sysHostViewportMouseInput(viewport, m_mousePos))
			return;

		const maIntVec2 viewportPos = viewport->ToViewport(maIntVec2(x, y));
		x = viewportPos.x;
		y = viewportPos.y;
	}
	else if (g_imGuiHost->IsImGuiItemsInFocus())
		return;

	if (g_consoleInput->MouseWheel(hscroll, vscroll))
		return;

	g_inputCommandBinder->OnVectorEvent(MOU_MOVE, maVec3(hscroll, vscroll, 0));

	if(eqAppStateMng::GetCurrentState())
		eqAppStateMng::GetCurrentState()->HandleMouseWheel(x, y, vscroll);
}

void CGameHost::JoyAxis_Event( short axis, short value )
{
	constexpr float invAxisInputScale = 1.0f / SHRT_MAX;

	// TODO: accumulate x and y value and process in input queue instead
	maVec3 axisValue(0);
	axisValue[0] = static_cast<float>(value)* invAxisInputScale;

	g_inputCommandBinder->OnVectorEvent( JOYSTICK_START_AXES + axis, axisValue);

	if(eqAppStateMng::GetCurrentState())
		eqAppStateMng::GetCurrentState()->HandleJoyAxis( axis, value );
}

void CGameHost::JoyButton_Event( short button, bool down)
{
	g_inputCommandBinder->OnPressEvent( JOYSTICK_START_KEYS + button, down );

	if(eqAppStateMng::GetCurrentState())
		eqAppStateMng::GetCurrentState()->HandleKeyPress( JOYSTICK_START_KEYS + button, down );
}

void CGameHost::TouchMotion_Event( float x, float y, int finger )
{
	// TODO: uses this!
}

void CGameHost::Touch_Event( float x, float y, int finger, bool down )
{
	g_inputCommandBinder->OnTouchEvent( finger, maVec2(x, y), down );
}

void CGameHost::ProcessKeyChar(const char* utfChar)
{
	g_imGuiHost->InputText(utfChar);

	CHostViewport* viewport = sysHostGetStateViewport();
	const bool viewportInput = viewport && (viewport->IsFocused() || g_consoleInput->IsVisible()) && !g_imGuiHost->IsTextInputActive();

	if (!viewportInput && g_imGuiHost->IsImGuiItemsInFocus())
		return;

	if(g_consoleInput->KeyChar(utfChar))
		return;

	// console does not take all characters
	if (g_consoleInput->IsVisible())
		return;

	// TODO: EqUI text input processing

	if (eqAppStateMng::GetCurrentState())
		eqAppStateMng::GetCurrentState()->HandleTextInput(utfChar);
}
