# System application overview — `shared/sys`

`sysLib` is the application framework for games and samples: the entry point, SDL window and event
loop, engine systems start-up and shutdown, the frame loop, app states, the developer console,
input routing, configs and screenshots. An application links `sysLib` (premake property
`gameapp` in the workspace, see [architecture.md](architecture.md)) and implements only its states.

| File | Contents |
|---|---|
| `sys_main.cpp` | Entry points (`WinMain`, `main`, Android), core and file system init, SDL message boxes |
| `sys_window.cpp/.h` | Window creation, SDL init, game loop (`sysHostInit`, `sysHostGameLoop`, `sysHostTerminate`) |
| `sys_host.cpp/.h` | `g_pHost` (`CGameHost`) — systems, frame, video modes, cursor, input events |
| `sys_state.cpp/.h` | `CAppStateBase`, `eqAppStateMng` — app states |
| `sys_viewport.cpp/.h` | `CHostViewport` — state rendering inside an ImGui window |
| `sys_in_console.cpp/.h` | `g_consoleInput` (`CEqConsoleInput`) — developer console, log |
| `sys_in_joystick.cpp/.h` | `CEqGameControllerSDL` — game controllers |
| `cfgloader.cpp/.h` | `WriteCfgFile`, `writecfg` |
| `sys_version.cpp/.h` | `ENGINE_NAME`, `ENGINE_VERSION`, `COMPILE_*`, `GetEngineBuildNumber()` |
| `scripting/` | Engine Lua state and bindings ([scripting_esl_overview.md](scripting_esl_overview.md)) |

`sysLib` also compiles `shared/input` ([input_overview.md](input_overview.md)) and uses
`renderUtilLib`, `equiLib`, `movieLib`, `scriptLib`, SDL2 and `imguiBackendLib` (`g_imGuiHost`,
`shared/imgui_backend`, which also contains the ImGui platform backend for SDL).

## Start-up and shutdown

```
WinMain / main
 ├─ CEqConsoleInput::SpewInit()                log capture for the console
 ├─ g_eqCore->Init(appName, commandLine)       E2.CONFIG, core interfaces (public_core.md)
 └─ sysMain()
     ├─ g_fileSystem->Init()                   (public_filesystem.md)
     ├─ eqAppStateMng::AppStartup(exitCode)    ← application: false exits here
     ├─ sysHostInit()
     │   ├─ SDL_Init(events, game controller, haptic)
     │   ├─ g_pHost->InitSystems()
     │   │   ├─ g_parallelJobs->Init()
     │   │   ├─ LoadModules()                  eqMatSystem module, LoadShaderLibrary("eqBaseShaders")
     │   │   ├─ eqAppStateMng::InitAppStates() ← application
     │   │   ├─ -user_cfg option, cfg/config_default.cfg
     │   │   ├─ window (vid_mode, vid_fullscreen, vid_screen), command line (+cmd value)
     │   │   ├─ g_matSystem->Init()            RHI on the SDL window
     │   │   ├─ g_fontCache, g_localizer (+GAME_VERSION, BUILD_NUMBER tokens),
     │   │   │  debugoverlay, g_imGuiHost (ImGui on the SDL window), equi::Manager,
     │   │   │  g_inputCommandBinder, g_consoleInput
     │   │   └─ REGISTER_INTERNAL_SHADERS()    material shaders compiled into the application
     │   └─ CEqGameControllerSDL::Init()
     ├─ sysHostGameLoop()
     └─ sysHostTerminate() → g_pHost->ShutdownSystems()
         ├─ eqAppStateMng::ChangeState(nullptr), g_parallelJobs->Wait()
         ├─ WriteCfgFile(user_cfg)             bindings + CV_ARCHIVE ConVars
         ├─ eqAppStateMng::ShutdownAppStates() ← application
         └─ systems shutdown, eqMatSystem unloaded, window destroyed
```

`InitAppStates` runs **before** the window and the material system exist: register states,
shader overrides and debug menus there, and create GPU resources in a state's `OnEnter` (the first
state is entered on the first frame).

`AppStartup` runs after the file system init. An application with a command line mode (egfMan2
compiling scripts) does its work there and returns `false`: `sysMain` shuts down the file system and
the core and returns `exitCode`, without the host, the window and the app states. Other
applications return `true`.

On Android, `main` also initializes JNI, extracts `E2.CONFIG` from the APK and mounts the OBB file
system before `sysMain`.

## Application contract — `eqAppStateMng`

The application provides these functions (see `samples/GPUDriven/states.cpp`,
`samples/Demo_RockPaperScissors/states.cpp`):

```cpp
namespace eqAppStateMng
{
const char* GetAppNameTitle() { return "My Game"; }

bool AppStartup(int& exitCode) { return true; }	// false exits with exitCode before the host

CAppStateBase* GetAppStateByType(int stateType) { return s_appStates[stateType]; }

bool InitAppStates()
{
	s_appStates[APP_STATE_GAME] = g_State_Game;
	g_audioSystem->Init();
	// shader overrides, ImGui debug menus, ...
	SetCurrentStateType(APP_STATE_GAME);
	return true;
}

void ShutdownAppStates() { ... }

bool IsPauseAllowed() { return true; }	// pause when the window loses focus
void SignalPause() {}					// called every frame while paused
}
```

`GetCurrentStateType()` returns `APP_STATE_NONE` (`0`) when there is no state, so a state of type
`0` cannot be told apart from "no state" by type.

## App states — `CAppStateBase`

A state is one mode of the application (menu, game, editor). Derive from `CAppStateBase`:

| Method | Called |
|---|---|
| `GetType()` | State type id (required) |
| `OnEnter(from)` / `OnLeave(to)` | When the state becomes current / stops being current |
| `PreUpdate(dt)` | Before `Update` |
| `Update(dt)` | Every frame (required); return `false` to switch to the next state |
| `Render()` | After `Update`: records the frame from the data `Update` prepared. Reads no game logic or script state, so it can run apart from the next `Update` |
| `UsesRenderThread()` | `true` when the frame may be presented by the render thread while the next `Update` runs (see [Render thread](#render-thread)); `false` by default |
| `HandleKeyPress`, `HandleMouseClick`, `HandleMouseMove`, `HandleMouseWheel`, `HandleJoyAxis` | Input not consumed by console / ImGui / EqUI |
| `HandleTextInput(utfText)` | Typed UTF-8 text not consumed by ImGui and console |
| `GetMouseCursorProperties(visible, centered)` | Cursor visibility and relative (centered) mouse mode |
| `GetTimescale()` | Time scale for this state's `dt` |
| `GetViewport()` | `CHostViewport` the state renders to, `nullptr` for the whole window (see [Host viewport](#host-viewport--chostviewport)) |

State management (`eqAppStateMng`):

- `SetCurrentState(state)` / `SetCurrentStateType(type)` — switch at the start of the next frame
  (`OnLeave` / `OnEnter` are called from `UpdateStates`).
- `ChangeState(state)` / `ChangeStateType(type)` — switch immediately. The left state loses its
  scheduled next state (`SetNextState`).
- `ScheduleNextState(state)` / `ScheduleNextStateType(type)` — set the state to switch to when the
  current state's `Update` returns `false` (`CAppStateBase::SetNextState(state, force)` does the
  same from inside a state).
- `GetCurrentState()` (returns the pending state if a switch is scheduled), `GetCurrentStateType()`,
  `GetNextState()`, `GetNextStateType()`.
- When there is no current state, the game loop exits.
- Events: `g_onBeginFrame`, `g_onEndFrame`, `g_onPreUpdateState`, `g_onPostUpdateState`,
  `g_onEnterState`, `g_onLeaveState` (`Event<>`, see [framework_ds.md](framework_ds.md)).

Lua scripts control states through `EqStateMgr` (`ChangeStateType`, `SetCurrentStateType`, ...).

## Game loop and frame

`sysHostGameLoop` polls SDL events and calls `g_pHost->Frame()` until quit (`exit` / `quit`
commands, window close, `HostQuitToDesktop()`). While the window is out of focus and
`IsPauseAllowed()` returns `true` and `sys_pauseOnFocusLoss` is 1 (default), frames are skipped and `SignalPause()` is called. After every
frame the loop sleeps `sys_sleep` ms (default 0, no sleep).

`CGameHost::Frame()`:

1. Measures time. With `sys_maxfps` set, the frame is skipped until enough time passed; the frame
   time is clamped to 0.001–0.1 s. With `r_vSyncInterval` set, see
   [Frame rate by the screen](#frame-rate-by-the-screen).
2. `g_onBeginFrame`, controller button repeats, cursor state.
3. `BeginScene`: decides whether the frame uses the render thread, otherwise `BeginRender`; console
   frame start, ImGui frame start (`g_imGuiHost->BeginFrame`, debug menus while the console is
   open).
4. `eqAppStateMng::UpdateStates(dt × state timescale × sys_timescale)` — the current state
   updates and prepares its frame, then `BeginRender` (when the state did not call it) and
   `eqAppStateMng::RenderStates()` calls its `Render`, which queues the command buffers. A state
   without `Render` still records in `Update`.
5. EqUI render, full-screen edge AA, `g_matSystem->SubmitQueuedCommandsAwaitable()` (skipped while
   work given to `QueueRenderWork` waits for the render thread).
6. Debug overlay with engine statistics (FPS, draw / dispatch counts, GPU and system memory),
   `r_showFPS`, `r_showFPSGraph`. Screenshot (without console / ImGui), then one render pass with
   the debug overlay, input debug drawing, console (`g_consoleInput->EndFrame`) and ImGui
   (`g_imGuiHost->EndFrame`). With a visible state viewport, EqUI, debug overlays, input debug
   drawing and the console go to the viewport target, ImGui is drawn in a separate backbuffer pass
   and the screenshot is taken after it (see [Host viewport](#host-viewport--chostviewport)).
7. `EndScene`: `g_matSystem->EndFrame()`, or hands the frame to the render thread.
8. Pending fullscreen toggle, `g_onEndFrame`.

### Frame rate by the screen

`r_vSyncInterval N` (0–4, default 0 = off) shows a frame once per N screen refreshes and replaces
`sys_maxfps` with `refresh rate / N`: on a 72 Hz screen 2 is 36 FPS. The refresh rate is of the
display with the window (`CGameHost::GetRefreshRate`, `host.GetRefreshRate` in Lua), `sys_maxfps` stays
in use when it is unknown.

| Case | What limits the frame rate |
|---|---|
| `r_vSync 1`, N = 1 | The presentation itself |
| `r_vSync 1`, N > 1, `ShaderAPICapabilities::presentIntervalSupport` | The presentation: D3D uses the sync interval of `Present`; Vulkan gives every frame the time to be shown at (`VK_GOOGLE_display_timing`, present in gamescope), counted from the time an earlier frame was really shown |
| `r_vSync 0` or no support | `FilterTime` as with `sys_maxfps`: the average rate is right, but the frames are not aligned to refreshes |

The Vulkan support turns on after the first reported presentation, until then `FilterTime` limits
the rate. `BeginFrame` of the Vulkan library also waits until the frame before the last presented one is
shown, otherwise frames gather in the swap chain queue and the input latency grows.

When the presentation limits the rate, a frame that is on time (within 1/4 of its interval) gets
exactly `N / refresh rate` as its frame time, the difference goes to the next frames. A late frame gets
the real time.

The frame limit of gamescope (Steam performance menu) multiplies the refresh interval, do not use it
together with N > 1.

### Render thread

`CGameHost` owns a worker thread (`HostRenderThread`) that presents the frame of a state that
uses it while the main thread runs the next frame: `Update`, Lua and spawns stay on the main
thread. Both run with `TP_ABOVE_NORMAL`: the frame goes before the loading jobs, and the threads which the main
thread wakes do not take its core. The frame uses the render thread when `sys_renderThread` is on (default), the current state
returns `UsesRenderThread()`, no state change is pending, no state viewport is shown, no screenshot
is requested and no ImGui debug menu or window is shown (they run in `BeginScene`, before
`BeginRender`, and may record rendering, like the EqUI scheme editor); otherwise it is drawn inline
as before.

| Method | Contract |
|---|---|
| `BeginRender()` | Waits for the render thread, then `g_matSystem->BeginFrame`, `r_wireframe` / `r_overdraw`. Once per frame; the state calls it at its snapshot point, before it records any rendering. The host calls it before `Render` and, for an inline frame, in `BeginScene` |
| `QueueRenderWork(work)` | Inline frame: runs `work` at once. Frame on the render thread: submits the commands queued so far and keeps `work` for the render thread |
| `WaitForRender()` | Waits until the render thread presents the previous frame. Window resize, focus, video mode changes and shutdown call it; the game calls it before it unloads or resets the world |

Order of a frame on the render thread:

```
main:    Update (… BeginRender: wait for frame N-1, BeginFrame …)  Render: QueueRenderWork(work), UI
         EndScene: g_matSystem->TakeQueuedCommands(UI) → signal      next Update …
render:                                                              work, queue UI, EndFrame (present)
```

The material system command queue is shared by both threads under a lock. Commands the main
thread queues in the next `Update` are submitted with the work's commands, before the UI of the
frame. A screenshot request draws the next frame inline.

### Full-screen anti-aliasing — `shared/render/EdgeAA.cpp`

`CRenderFullScreenEdgeAA` (`g_fullScreenEdgeAA`) anti-aliases the back buffer after the scene and
EqUI, before the debug overlay, console and ImGui. It is skipped while a state viewport is visible and
in the frames where the application called `RenderScene`. `r_aa` selects the mode:

| `r_aa` | Mode | Passes |
|---|---|---|
| 0 | Off | — |
| 1 | FXAA 3.11 | `EdgeAA` compute: back buffer → `_rt_AAFramebuffer` with luma in alpha; `EdgeAA` material draws into the back buffer (`r_fxaaQualitySubpix`, `r_fxaaQualityEdgeThreshold`, `r_fxaaQualityEdgeThresholdMin`) |
| 2 (default) | SMAA 1x | Same back buffer copy, then `SMAA` shader passes `EdgeDetection` (luma edges → `_rt_SMAAEdges`, RG8), `BlendingWeight` (→ `_rt_SMAABlend`, RGBA8), `NeighborhoodBlending` into the back buffer |

- `r_aa` is declared in `sys_host.cpp`: `CGameHost::InitSystems` passes it to `Init(mode)`, and its
  change callback calls `SetMode(mode)`, which re-creates the resources (`Shutdown` + `Init`) once
  initialized. `Init` creates only the resources of the mode (none for 0, FXAA ones for 1, FXAA and
  SMAA ones for 2).
- `PreRender(cmdRecorder)` records the copy and, for SMAA, the edge and weight passes;
  `Render(rendPassRecorder)` draws the final pass inside the host's back buffer render pass.
- `RenderScene(cmdRecorder, scene)` anti-aliases the scene texture in place, for an application that
  stretches a smaller scene to the back buffer (`r_renderScale`). The host then skips its pass in this
  frame, so the UI is not anti-aliased.
- `PreRender(cmdRecorder, source)` takes another texture instead of the back buffer, for example an offscreen image. Such an instance is created with its own name suffix. SMAA keeps the alpha of
  the target.
- SMAA tuning: `r_smaaThreshold` (0.1), `r_smaaMaxSearchSteps` (16), `r_smaaMaxSearchStepsDiag` (8),
  `r_smaaCornerRounding` (25) — the defaults are the SMAA `HIGH` preset, `0.05` / `32` / `16` / `25`
  is `ULTRA`. They are written into the `SMAAParams` uniform buffer every frame.
- The SMAA shader is E2Base `shadersSRC/SMAA.def` / `source_SMAA.fx`; the pass is a vertex layout
  without a layout file (`EdgeDetection`, `BlendingWeight`, `NeighborhoodBlending`), selected by
  `ShaderVertexLayoutId` of the render pipeline. `common/smaa.h` is the unmodified reference
  `SMAA.hlsl` (iryoku/smaa, MIT), set up for Slang at the top of `source_SMAA.fx`. Every texture is
  sampled with one linear clamp sampler at level 0, because WGSL forbids implicit-derivative sampling
  after the `discard` of the edge detection pass. The C++ `SMAAParams` must match the shader struct.
- The area and search lookup textures come from `src_dependency/smaa` (`AreaTex.h`, `SearchTex.h`)
  and are created at `Init` as procedural textures `_smaaAreaTex` (RG8) and `_smaaSearchTex` (R8).
- If the SMAA pipelines cannot be created, `r_aa 2` falls back to FXAA.

The ImGui renderer backend (`imgui_impl_matsystem.cpp`) draws through material system dynamic meshes,
which hold up to 32767 vertices and indices. It sets `ImGuiBackendFlags_RendererHasVtxOffset`, so
ImGui can put more than 65535 vertices into one draw list with 16-bit indices, and splits draw
commands by triangles into chunks that are packed into dynamic meshes. User callbacks draw the
pending chunks first.

Dear ImGui (`src_dependency/imgui`, 1.93) makes its textures itself: the renderer backend sets
`ImGuiBackendFlags_RendererHasTextures` and handles the texture requests of each frame
(`ImDrawData::Textures`) before drawing. A requested texture (the font atlas, which grows when new
glyphs or font sizes are used) becomes a lockable RGBA8 texture `_imgui<id>`, `ImTextureData::TexID`
is the `ITexture` pointer; an update uploads the whole texture from the ImGui copy. Other textures
are drawn by passing an `ITexture` pointer as `ImTextureID`.

The platform backend (`imgui_impl_sys.cpp`) gets the input as events from the host: engine key codes
(SDL scancodes and the gamepad buttons `KEY_JOY_*`) are mapped to `ImGuiKey` with the modifier keys,
mouse buttons, wheel and text are queued with `io.Add*Event`, and the mouse position and cursor are
updated each frame while an ImGui item is shown. Code checks keys with `ImGuiKey_*`
(`ImGui::IsKeyPressed(ImGuiKey_Escape)`), not with engine key codes. The style is read from
`resources/imgui/style.txt` (E2Base): the `Colors` section by `ImGuiCol_` names and the
`ImGuiStyle` fields.

The places and sizes of the windows are kept in `imgui_<application name>.ini` of the working directory
(`imgui_DrvSyn.ini`, `imgui_LevelEditor.ini`, `imgui_egfMan2.ini`). If it has no windows yet, they are
taken from `imgui.ini`, which was common for all programs.

Tools (LevelEditor, egfMan2) turn on the interface scale with `g_imGuiHost->EnableScale()` in
`InitAppStates`, before the user configuration is loaded. In the game and other programs there is no
scale: it is always 1 and the ConVar below is not registered.

The archived ConVar `imgui_scale` is the scale of the ImGui interface: `0` (default) is the scale of
the display the window is on (the process is per-monitor DPI aware, `sysHostInit`), other values are
the own scale of the user, up to 4 and not less than 0.5. The scale of the display is known on Windows
only, it is 1 on other systems. The host checks it before each frame, so a changed value and a window
moved to a display with another scale are applied at once:

- the fonts are drawn at the scaled size (`ImGuiStyle::FontScaleDpi`), so they stay sharp; the style of
  `style.txt` is scaled with `ScaleAllSizes` (above the scale 1 only). The ImNodes style is not scaled;
- the sizes of the windows are multiplied by the change of the scale, their positions are kept.
  The scale they were made for is in the ini file (`[EqScale][Windows]`), so sizes saved at another
  scale are converted at the start. Tables rescale their columns themselves.

ImGui coordinates stay window pixels: the mouse, host viewports and render targets need no conversion.
Sizes written in the code of the tools are made for the scale 1 and go through `imgui_backend/imgui_scale.h`:
`ImGuiScaled(size)` / `ImGuiScaled(x, y)` for sizes in whole pixels and `ImGuiScale()` as a factor
for line thickness and radiuses. Sizes kept in ConVars or files are stored at the scale 1. Sizes made
of the font and the style (`GetFontSize`, `GetFrameHeight`, `ItemSpacing`) are scaled already.

Editable points look the same in all editors, a circle with a black outline: `DbgPoint` (see
[public_rendering_overview.md](public_rendering_overview.md#primitives), also in Lua) in a 3D scene, `ImGuiDrawPoint`
(`imgui_backend/imgui_points.h`) on a map or a canvas. `IMGUI_POINT_NORMAL` is white, `IMGUI_POINT_SELECTED` yellow,
`IMGUI_POINT_INACTIVE` gray, other colors tell the kind of a point.

The Lua bindings of ImGui (`src_dependency/imgui_lua`) are generated from `imgui.h`: run
`perl generate_imgui_bindings.pl < ../imgui/imgui.h > imgui_iterator.inl` in that directory after
updating ImGui.

ImGui draws everything with translucent blending, so a texture's alpha is treated as coverage.
Render targets whose alpha is not coverage (scene targets, previews) are drawn without blending:
`ImGui_ImplMatSystem_AddImageOpaque`, or `ImGui_ImplMatSystem_BeginOpaque` /
`ImGui_ImplMatSystem_EndOpaque` around draw list commands (`imgui_impl_matsystem.h`). These add draw
list callbacks, so each block flushes the pending chunks; group many images into one block.
Anti-aliased lines and text inside a block lose their smooth edges. Blending is reset to translucent
at the start of each draw list and on `ImDrawCallback_ResetRenderState`.

`GetFrameTime()` returns the current frame time; `GetWindowSize()`, `GetDefaultFont()`,
`GetWindowHandle()`.

## Window and video modes

- ConVars: `vid_mode` (`"1024x768"`), `vid_fullscreen`, `vid_screen`, `vid_maximized`, `vid_bpp`,
  `r_antialiasing`.
- `vid_maximized` creates the window maximized; `SetWindowedMode()` keeps the size of a maximized
  window instead of applying `vid_mode`.
- `SetFullscreenMode(screenSize)`, `SetWindowedMode()`, `ToggleFullscreen()` (also Right Alt +
  Enter), `ApplyVideoMode()`, `GetVideoModes(list)`, `IsWindowed()`; commands
  `sys_set_fullscreen`, `sys_set_windowed`, `sys_vmode_list`.
- `SetWindowTitle(title)` can be called at any time, the title is applied when the window and the
  renderer exist (`InitAppStates` runs before them); non-retail builds append the renderer,
  configuration, platform and build number.
- Text input for on-screen keyboards: `RequestTextInput()`, `ReleaseTextInput()`,
  `IsTextInputShown()`.
- Cursor: controlled by the current state (`GetMouseCursorProperties`); it is always shown and
  never centered while the console or EqUI windows are open. `SetCursorPosition(x, y)`,
  `IsCursorVisible()` (false when centered; `host.IsCursorVisible()` in Lua).

## Input routing

SDL events are translated to engine key codes (see [input_overview.md](input_overview.md)) and
dispatched by `CGameHost`:

| Event | Order |
|---|---|
| Keyboard | console toggle key → ImGui → console → EqUI → state `HandleKeyPress` |
| Mouse buttons | ImGui → console → EqUI → (touch emulation with `m_clicks_to_touch`) → state `HandleMouseClick` |
| Mouse movement | console / ImGui position → EqUI → `g_inputCommandBinder->OnVectorEvent(MOU_MOVE)` → state `HandleMouseMove` |
| Mouse wheel | ImGui → console → binder (`MOU_MOVE`) → state `HandleMouseWheel` |
| Controller buttons / axes | binder → state `HandleKeyPress` / `HandleJoyAxis` |
| Touch | binder touch zones |
| Text input | ImGui → console → state `HandleTextInput` (not while the console is visible) |

With a visible state viewport (`GetViewport()`), the console, EqUI and the state receive mouse
buttons, movement and wheel only over the viewport, in viewport coordinates. Keys and text go past
the ImGui check while the viewport window is focused or the console is open, unless an ImGui text
field is active. See [Host viewport](#host-viewport--chostviewport).

Keyboard keys and mouse buttons reach command bindings only if the state forwards them to
`g_inputCommandBinder->OnPressEvent` (see [input_overview.md](input_overview.md)). Input is ignored
for 0.25 s after the window regains focus.

ImGui (`g_imGuiHost->Input*`) receives keys, mouse buttons, wheel and text first. While an ImGui
item is hovered, active or focused, or ImGui wants the mouse / keyboard
(`g_imGuiHost->IsImGuiItemsInFocus()`), the event goes no further; key releases still reach the
console so its modifier state does not stick.

## Host viewport — `CHostViewport`

A state can render into a render target shown in an ImGui window instead of the whole window
(tools with panels around the scene). The state owns a `CHostViewport` and returns it from
`CAppStateBase::GetViewport()`.

```cpp
CHostViewport m_viewport{ "egfman2_scene" };

CHostViewport* GetViewport() override { return &m_viewport; }

// ImGui handler (runs in BeginScene, before Update)
if (ImGui::Begin("Scene"))
	m_viewport.DrawImGui();	// fills the available content region
ImGui::End();

// Update
const maIntVec2 viewSize = m_viewport.GetSize();
projMat = maPerspectiveMatrixY(fov, viewSize.x, viewSize.y, zNear, zFar);
g_renderAPI->BeginRenderPass(
	Builder<RenderPassDesc>()
	.ColorTarget(m_viewport.GetColorTarget(), true, clearColor)
	.DepthStencilTarget(m_viewport.GetDepthTarget())
	.DepthClear()
	.End());
```

- `DrawImGui(size)` resizes the color and depth targets (backbuffer formats and samplers, so the
  depth target can be sampled like the default depth buffer; `ResizeRenderTarget`)
  to the drawn size and puts an invisible button with the image in the current ImGui window. The
  image is drawn without blending (`ImGui_ImplMatSystem_AddImageOpaque`): the alpha written by the
  state is ignored. The viewport is *visible* only in a frame where `DrawImGui` was called.
- Viewports are disabled in `Retail` and `Profile` builds (`HOST_VIEWPORT_ENABLED` in
  `sys_viewport.h`): `DrawImGui` does nothing and the viewport is never visible.
- When the viewport is not visible (ImGui window closed, `Retail` or `Profile` build),
  `GetColorTarget`, `GetDepthTarget` and `GetSize` return the backbuffer, the default depth buffer
  and the window size, and the host routes input as without a viewport.
- Input: mouse coordinates passed to the state handlers are relative to the viewport. A button
  pressed over the viewport captures the mouse until all captured buttons are released, so drags
  continue outside the viewport. Mouse movement and wheel reach the state while the mouse is over
  the viewport or captured. The release of a key the state got pressed always reaches it, so
  keys do not stick when focus moves away; keys pressed while ImGui had the keyboard (typing into
  a text field) are not released in the state.
- `CGameHost::SetCursorPosition` takes viewport coordinates, and a centered cursor
  (`GetMouseCursorProperties`) is warped to the viewport center.
- `GetScreenRect`, `ToViewport`, `ToWindow` convert between window and viewport coordinates.
- The state viewport is the main viewport: the host draws EqUI (`equi::Manager->Render(target)`,
  view frame of the viewport size), debug overlays (`debugoverlay->Draw` with the viewport targets),
  `r_showFPS`, input debug drawing and the console only into it. ImGui stays in the window
  backbuffer. Full-screen edge AA is skipped: its luma pass needs a storage source texture.
- `screenshot` with a visible viewport saves the whole window with ImGui, since the viewport gets
  to the backbuffer only through ImGui.

## Developer console — `g_consoleInput`

- Opened by the key bound to `toggleconsole` (`bind GRAVE toggleconsole` in
  `cfg/config_default.cfg`). `CGameHost::Key_Event` checks this key before any other input
  handling, so it works while ImGui has focus; with the console open, Shift + the key toggles the
  log view. Also `con_toggle` / `+con_toggle`, `con_show`, `con_show_full`, `con_hide`; `clear`,
  `help`.
- Executes console commands (see [framework_core.md](framework_core.md)) with autocompletion,
  variants, history and a log view. With the Lua state initialized, input that fails as a command
  is executed as Lua (`SetAlternateHandler`, see [scripting_esl_overview.md](scripting_esl_overview.md)).
- With `con_forceLatinChars 1` (default) `KeyPress` types the characters of the US layout by the key
  scancodes, whatever the system layout is, and the text event of that key is skipped. Keys without a
  character (numpad) and screen keyboards still type by the text events. With `0` only the text events
  are used, characters outside ASCII are skipped.
- Suggestions, `Tab` and the highlight work with the statement after the last `;`. The box of a command
  description wraps the text and takes the height of its lines.
- The log is scrolled by the mouse wheel, `PageUp` / `PageDown`, `Home` and `End`.
- ConVars: `con_size`, `con_suggest`, `con_minicon`, `con_minicon_time`, `con_forceLatinChars`.
- ImGui is run by the host (`g_imGuiHost`, `shared/imgui_backend`), not the console: ImGui
  windows registered with `g_imGuiHost->AddDebugHandler` are always drawn, and the debug menu bar
  with `AddDebugMenu(path, handler)` entries is shown while the console is open.
- `CEqConsoleInput::SpewInit` captures engine log output for the console log from the start.

## Configuration files

| File | When |
|---|---|
| `cfg/config_default.cfg` | Executed during start-up (after `InitAppStates`) — default bindings and settings |
| User config (`user_cfg` ConVar, default `cfg/user.cfg`; `-user_cfg <file>` on the command line) | Written on shutdown by `WriteCfgFile`: `unbindall`, all non-custom bindings and `seti <cvar> <value>` for every `CV_ARCHIVE` ConVar. `exec_user_cfg` executes it |
| Command line | `+command value` pairs executed after the configs (`g_cmdLine->ExecuteCommandLine`) |

`writecfg [file]` writes the config manually.

## Other features

- `screenshot [name]` — saves the next frame as JPEG (`screenshots/screenshot_NNNN.jpg` or
  `<name>.jpg`, quality `screenshot_JpegQuality`).
- `sys_timescale` (cheat), `sys_maxfps`, `r_vSyncInterval`, `sys_sleep`.
- `m_sensitivity`, `m_invert`, `m_clicks_to_touch` — mouse settings.
- `__cheats` (protected, invisible) — enables `CV_CHEAT` variables; on by default in non-retail
  builds.
- Engine message boxes (`MsgBox*`, asserts) use SDL message boxes.
- Lua: `host` table (frame time, video modes, text input, window size), `buildInfo`, `EqStateMgr`
  (see [scripting_esl_overview.md](scripting_esl_overview.md)).
