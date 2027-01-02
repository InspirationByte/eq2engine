
// dear imgui: Platform Backend for Equilibrium based on SDL2
// The host passes the input as events (engine key codes, mouse buttons, wheel, text), the mouse
// position and the cursor are updated every frame.
#include "core/core_common.h"
#include "core/IFileSystem.h"

// SDL
#include <SDL.h>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#include "imgui_impl_sys.h"
#include "imgui_internal.h"
#include "input/in_keys_ident.h"

#if SDL_VERSION_ATLEAST(2,0,4) && !defined(__EMSCRIPTEN__) && !defined(__ANDROID__) && !(defined(__APPLE__) && TARGET_OS_IOS)
#define SDL_HAS_CAPTURE_AND_GLOBAL_MOUSE    1
#else
#define SDL_HAS_CAPTURE_AND_GLOBAL_MOUSE    0
#endif
#define SDL_HAS_MOUSE_FOCUS_CLICKTHROUGH    SDL_VERSION_ATLEAST(2,0,5)

// SDL Data
struct ImGui_ImplEq_Data
{
    SDL_Window* Window{ nullptr };
    Uint64      Time{ 0 };
    SDL_Cursor* MouseCursors[ImGuiMouseCursor_COUNT]{ nullptr };
    char*       ClipboardTextData{ nullptr };
    bool        MouseCanUseGlobalState{ false };
};

// Backend data stored in io.BackendPlatformUserData to allow support for multiple Dear ImGui contexts
static ImGui_ImplEq_Data* ImGui_ImplEq_GetBackendData()
{
    return ImGui::GetCurrentContext() ? (ImGui_ImplEq_Data*)ImGui::GetIO().BackendPlatformUserData : nullptr;
}

// Functions
static const char* ImGui_ImplEq_GetClipboardText(ImGuiContext*)
{
    ImGui_ImplEq_Data* bd = ImGui_ImplEq_GetBackendData();
    if (bd->ClipboardTextData)
        SDL_free(bd->ClipboardTextData);
    bd->ClipboardTextData = SDL_HasClipboardText() ? SDL_GetClipboardText() : nullptr;
    return bd->ClipboardTextData;
}

static void ImGui_ImplEq_SetClipboardText(ImGuiContext*, const char* text)
{
    SDL_SetClipboardText(text);
}

static void ImGui_ImplEq_PlatformSetImeData(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData* data)
{
    if (!data->WantVisible)
        return;

    SDL_Rect r;
    r.x = (int)data->InputPos.x;
    r.y = (int)data->InputPos.y;
    r.w = 1;
    r.h = (int)data->InputLineHeight;
    SDL_SetTextInputRect(&r);
}

// engine key codes (SDL scancodes, joystick buttons) to ImGui keys
static ImGuiKey ImGui_ImplEq_KeyToImGuiKey(int key)
{
    if (key >= KEY_A && key <= KEY_Z)
        return (ImGuiKey)(ImGuiKey_A + (key - KEY_A));
    if (key >= KEY_1 && key <= KEY_9)
        return (ImGuiKey)(ImGuiKey_1 + (key - KEY_1));
    if (key >= KEY_F1 && key <= KEY_F12)
        return (ImGuiKey)(ImGuiKey_F1 + (key - KEY_F1));
    if (key >= KEY_NUMPAD1 && key <= KEY_NUMPAD9)
        return (ImGuiKey)(ImGuiKey_Keypad1 + (key - KEY_NUMPAD1));

    switch (key)
    {
        case KEY_0: return ImGuiKey_0;
        case KEY_NUMPAD0: return ImGuiKey_Keypad0;
        case KEY_TAB: return ImGuiKey_Tab;
        case KEY_LEFTARROW: return ImGuiKey_LeftArrow;
        case KEY_RIGHTARROW: return ImGuiKey_RightArrow;
        case KEY_UPARROW: return ImGuiKey_UpArrow;
        case KEY_DOWNARROW: return ImGuiKey_DownArrow;
        case KEY_PGUP: return ImGuiKey_PageUp;
        case KEY_PGDN: return ImGuiKey_PageDown;
        case KEY_HOME: return ImGuiKey_Home;
        case KEY_END: return ImGuiKey_End;
        case KEY_INSERT: return ImGuiKey_Insert;
        case KEY_DELETE: return ImGuiKey_Delete;
        case KEY_BACKSPACE: return ImGuiKey_Backspace;
        case KEY_SPACE: return ImGuiKey_Space;
        case KEY_ENTER: return ImGuiKey_Enter;
        case KEY_ESCAPE: return ImGuiKey_Escape;
        case KEY_GRAVE: return ImGuiKey_GraveAccent;
        case KEY_MINUS: return ImGuiKey_Minus;
        case KEY_EQUALS: return ImGuiKey_Equal;
        case KEY_LBRACKET: return ImGuiKey_LeftBracket;
        case KEY_RBRACKET: return ImGuiKey_RightBracket;
        case KEY_BACKSLASH: return ImGuiKey_Backslash;
        case KEY_SEMICOLON: return ImGuiKey_Semicolon;
        case SDL_SCANCODE_APOSTROPHE: return ImGuiKey_Apostrophe;
        case KEY_COMMA: return ImGuiKey_Comma;
        case KEY_PERIOD: return ImGuiKey_Period;
        case KEY_SLASH: return ImGuiKey_Slash;
        case KEY_CAPSLOCK: return ImGuiKey_CapsLock;
        case KEY_PAUSE: return ImGuiKey_Pause;
        case KEY_ADD: return ImGuiKey_KeypadAdd;
        case KEY_SUBTRACT: return ImGuiKey_KeypadSubtract;
        case KEY_MULTIPLY: return ImGuiKey_KeypadMultiply;
        case KEY_DIVIDE: return ImGuiKey_KeypadDivide;
        case KEY_KP_ENTER: return ImGuiKey_KeypadEnter;
        case SDL_SCANCODE_KP_PERIOD: return ImGuiKey_KeypadDecimal;
        case SDL_SCANCODE_LCTRL: return ImGuiKey_LeftCtrl;
        case SDL_SCANCODE_RCTRL: return ImGuiKey_RightCtrl;
        case SDL_SCANCODE_LSHIFT: return ImGuiKey_LeftShift;
        case SDL_SCANCODE_RSHIFT: return ImGuiKey_RightShift;
        case SDL_SCANCODE_LALT: return ImGuiKey_LeftAlt;
        case SDL_SCANCODE_RALT: return ImGuiKey_RightAlt;
        case SDL_SCANCODE_LGUI: return ImGuiKey_LeftSuper;
        case SDL_SCANCODE_RGUI: return ImGuiKey_RightSuper;
        case KEY_JOY_A: return ImGuiKey_GamepadFaceDown;
        case KEY_JOY_B: return ImGuiKey_GamepadFaceRight;
        case KEY_JOY_X: return ImGuiKey_GamepadFaceLeft;
        case KEY_JOY_Y: return ImGuiKey_GamepadFaceUp;
        case KEY_JOY_BACK: return ImGuiKey_GamepadBack;
        case KEY_JOY_START: return ImGuiKey_GamepadStart;
        case KEY_JOY_LSTICK: return ImGuiKey_GamepadL3;
        case KEY_JOY_RSTICK: return ImGuiKey_GamepadR3;
        case KEY_JOY_LSHOULDER: return ImGuiKey_GamepadL1;
        case KEY_JOY_RSHOULDER: return ImGuiKey_GamepadR1;
        case KEY_JOY_DPAD_UP: return ImGuiKey_GamepadDpadUp;
        case KEY_JOY_DPAD_DOWN: return ImGuiKey_GamepadDpadDown;
        case KEY_JOY_DPAD_LEFT: return ImGuiKey_GamepadDpadLeft;
        case KEY_JOY_DPAD_RIGHT: return ImGuiKey_GamepadDpadRight;
        default: break;
    }
    return ImGuiKey_None;
}

void ImGui_ImplEq_InputKeyPress(int key, bool down)
{
    ImGuiIO& io = ImGui::GetIO();

    const SDL_Keymod keyMods = SDL_GetModState();
    io.AddKeyEvent(ImGuiMod_Ctrl, (keyMods & KMOD_CTRL) != 0);
    io.AddKeyEvent(ImGuiMod_Shift, (keyMods & KMOD_SHIFT) != 0);
    io.AddKeyEvent(ImGuiMod_Alt, (keyMods & KMOD_ALT) != 0);
#ifdef _WIN32
    io.AddKeyEvent(ImGuiMod_Super, false);
#else
    io.AddKeyEvent(ImGuiMod_Super, (keyMods & KMOD_GUI) != 0);
#endif

    const ImGuiKey imguiKey = ImGui_ImplEq_KeyToImGuiKey(key);
    if (imguiKey == ImGuiKey_None)
        return;

    io.AddKeyEvent(imguiKey, down);
    io.SetKeyEventNativeData(imguiKey, key, key);
}

void ImGui_ImplEq_InputText(const char* keyInput)
{
    ImGuiIO& io = ImGui::GetIO();
    io.AddInputCharactersUTF8(keyInput);
}

void ImGui_ImplEq_InputMousePress(int button, bool pressed)
{
    if (button < MOU_B1 || button > MOU_B5)
        return;

    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_Mouse);
    io.AddMouseButtonEvent(button - MOU_B1, pressed);
}

void ImGui_ImplEq_InputMouseWheel(int h, int v)
{
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_Mouse);
    io.AddMouseWheelEvent(-(float)h, (float)v);
}

void ImGui_ImplEq_InputFocus(bool focused)
{
    ImGuiIO& io = ImGui::GetIO();
    io.AddFocusEvent(focused);
}

static bool ImGui_ImplEq_Init(SDL_Window* window)
{
    ImGuiIO& io = ImGui::GetIO();
    IM_ASSERT(io.BackendPlatformUserData == nullptr && "Already initialized a platform backend!");

    // Check and store if we are on a SDL backend that supports global mouse position
    // ("wayland" and "rpi" don't support it, but we chose to use a white-list instead of a black-list)
    bool mouse_can_use_global_state = false;
#if SDL_HAS_CAPTURE_AND_GLOBAL_MOUSE
    const char* sdl_backend = SDL_GetCurrentVideoDriver();
    const char* global_mouse_whitelist[] = { "windows", "cocoa", "x11", "DIVE", "VMAN" };
    for (int n = 0; n < IM_ARRAYSIZE(global_mouse_whitelist); n++)
        if (strncmp(sdl_backend, global_mouse_whitelist[n], strlen(global_mouse_whitelist[n])) == 0)
            mouse_can_use_global_state = true;
#endif

    // Setup backend capabilities flags
    ImGui_ImplEq_Data* bd = IM_NEW(ImGui_ImplEq_Data)();
    io.BackendPlatformUserData = (void*)bd;
    io.BackendPlatformName = "E2Engine_SDL2";
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;       // We can honor GetMouseCursor() values (optional)
    io.BackendFlags |= ImGuiBackendFlags_HasSetMousePos;        // We can honor io.WantSetMousePos requests (optional, rarely used)

    bd->Window = window;
    bd->MouseCanUseGlobalState = mouse_can_use_global_state;

    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
    platform_io.Platform_SetClipboardTextFn = ImGui_ImplEq_SetClipboardText;
    platform_io.Platform_GetClipboardTextFn = ImGui_ImplEq_GetClipboardText;
    platform_io.Platform_ClipboardUserData = nullptr;
    platform_io.Platform_SetImeDataFn = ImGui_ImplEq_PlatformSetImeData;

    // Load mouse cursors
    bd->MouseCursors[ImGuiMouseCursor_Arrow] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
    bd->MouseCursors[ImGuiMouseCursor_TextInput] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_IBEAM);
    bd->MouseCursors[ImGuiMouseCursor_ResizeAll] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZEALL);
    bd->MouseCursors[ImGuiMouseCursor_ResizeNS] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZENS);
    bd->MouseCursors[ImGuiMouseCursor_ResizeEW] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZEWE);
    bd->MouseCursors[ImGuiMouseCursor_ResizeNESW] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZENESW);
    bd->MouseCursors[ImGuiMouseCursor_ResizeNWSE] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZENWSE);
    bd->MouseCursors[ImGuiMouseCursor_Hand] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND);
    bd->MouseCursors[ImGuiMouseCursor_Wait] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
    bd->MouseCursors[ImGuiMouseCursor_Progress] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAITARROW);
    bd->MouseCursors[ImGuiMouseCursor_NotAllowed] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NO);

    // Set SDL hint to receive mouse click events on window focus, otherwise SDL doesn't emit the event.
    // Without this, when clicking to gain focus, our widgets wouldn't activate even though they showed as hovered.
#if SDL_HAS_MOUSE_FOCUS_CLICKTHROUGH
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
#endif

    return true;
}

bool ImGui_ImplEq_InitForSDL(SDL_Window* window)
{
    return ImGui_ImplEq_Init(window);
}

void ImGui_ImplEq_Shutdown()
{
    ImGui_ImplEq_Data* bd = ImGui_ImplEq_GetBackendData();
    IM_ASSERT(bd != nullptr && "No platform backend to shutdown, or already shutdown?");
    ImGuiIO& io = ImGui::GetIO();

    if (bd->ClipboardTextData)
        SDL_free(bd->ClipboardTextData);
    for (ImGuiMouseCursor cursor_n = 0; cursor_n < ImGuiMouseCursor_COUNT; cursor_n++)
        SDL_FreeCursor(bd->MouseCursors[cursor_n]);

    io.BackendPlatformName = nullptr;
    io.BackendPlatformUserData = nullptr;
    io.BackendFlags &= ~(ImGuiBackendFlags_HasMouseCursors | ImGuiBackendFlags_HasSetMousePos);
    IM_DELETE(bd);
}

static void ImGui_ImplEq_UpdateMouseCursor()
{
    ImGuiIO& io = ImGui::GetIO();
    if (io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange)
        return;
    ImGui_ImplEq_Data* bd = ImGui_ImplEq_GetBackendData();

    ImGuiMouseCursor imgui_cursor = ImGui::GetMouseCursor();
    if (io.MouseDrawCursor || imgui_cursor == ImGuiMouseCursor_None)
    {
        // Hide OS mouse cursor if imgui is drawing it or if it wants no cursor
        SDL_ShowCursor(SDL_FALSE);
    }
    else
    {
        // Show OS mouse cursor
        SDL_SetCursor(bd->MouseCursors[imgui_cursor] ? bd->MouseCursors[imgui_cursor] : bd->MouseCursors[ImGuiMouseCursor_Arrow]);
        SDL_ShowCursor(SDL_TRUE);
    }
}

void ImGui_ImplEq_UpdateMousePos()
{
    ImGui_ImplEq_Data* bd = ImGui_ImplEq_GetBackendData();
    ImGuiIO& io = ImGui::GetIO();

    // Obtain focused and hovered window. We forward mouse input when focused or when hovered (and no other window is capturing)
#if SDL_HAS_CAPTURE_AND_GLOBAL_MOUSE
    SDL_Window* focused_window = SDL_GetKeyboardFocus();
    SDL_Window* hovered_window = SDL_HAS_MOUSE_FOCUS_CLICKTHROUGH ? SDL_GetMouseFocus() : nullptr; // This is better but is only reliably useful with SDL 2.0.5+ and SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH.
    SDL_Window* mouse_window = nullptr;
    if (hovered_window && bd->Window == hovered_window)
        mouse_window = hovered_window;
    else if (focused_window && bd->Window == focused_window)
        mouse_window = focused_window;

    // SDL_CaptureMouse() let the OS know e.g. that our imgui drag outside the SDL window boundaries shouldn't e.g. trigger other operations outside
    SDL_CaptureMouse(ImGui::IsAnyMouseDown() ? SDL_TRUE : SDL_FALSE);
#else
    // SDL 2.0.3 and non-windowed systems: single-viewport only
    SDL_Window* mouse_window = (SDL_GetWindowFlags(bd->Window) & SDL_WINDOW_INPUT_FOCUS) ? bd->Window : nullptr;
#endif

    if (mouse_window == nullptr)
    {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        return;
    }

    // Set OS mouse position from Dear ImGui if requested (rarely used, only when io.ConfigNavMoveSetMousePos is enabled by user)
    if (io.WantSetMousePos)
        SDL_WarpMouseInWindow(bd->Window, (int)io.MousePos.x, (int)io.MousePos.y);

    if (bd->MouseCanUseGlobalState)
    {
        // Single-viewport mode: mouse position in client window coordinates (io.MousePos is (0,0) when the mouse is on the upper-left corner of the app window)
        // Unlike local position obtained earlier this will be valid when straying out of bounds.
        int mouse_x_global, mouse_y_global;
        SDL_GetGlobalMouseState(&mouse_x_global, &mouse_y_global);
        int window_x, window_y;
        SDL_GetWindowPosition(mouse_window, &window_x, &window_y);
        io.AddMousePosEvent((float)(mouse_x_global - window_x), (float)(mouse_y_global - window_y));
    }
    else
    {
        int mouse_x_local, mouse_y_local;
        SDL_GetMouseState(&mouse_x_local, &mouse_y_local);
        io.AddMousePosEvent((float)mouse_x_local, (float)mouse_y_local);
    }

    ImGui_ImplEq_UpdateMouseCursor();
}

float ImGui_ImplEq_GetSystemScale()
{
#ifdef _WIN32
    // SDL gives the physical DPI of the monitor on other systems, not the scale set by the user
    ImGui_ImplEq_Data* bd = ImGui_ImplEq_GetBackendData();
    float dpi = 0.0f;
    if (bd && SDL_GetDisplayDPI(SDL_GetWindowDisplayIndex(bd->Window), &dpi, nullptr, nullptr) == 0 && dpi > 0.0f)
        return dpi / 96.0f;
#endif
    return 1.0f;
}

void ImGui_ImplEq_NewFrame()
{
    ImGui_ImplEq_Data* bd = ImGui_ImplEq_GetBackendData();
    IM_ASSERT(bd != nullptr && "Did you call ImGui_ImplEq_Init()?");
    ImGuiIO& io = ImGui::GetIO();

    // Setup display size (every frame to accommodate for window resizing)
    int w, h;
    int display_w, display_h;
    SDL_GetWindowSize(bd->Window, &w, &h);
    if (SDL_GetWindowFlags(bd->Window) & SDL_WINDOW_MINIMIZED)
        w = h = 0;
    SDL_GL_GetDrawableSize(bd->Window, &display_w, &display_h);
    io.DisplaySize = ImVec2((float)w, (float)h);
    if (w > 0 && h > 0)
        io.DisplayFramebufferScale = ImVec2((float)display_w / w, (float)display_h / h);

    // Setup time step (we don't use SDL_GetTicks() because it is using millisecond resolution)
    static Uint64 frequency = SDL_GetPerformanceFrequency();
    Uint64 current_time = SDL_GetPerformanceCounter();
    if (current_time <= bd->Time)
        current_time = bd->Time + 1;
    io.DeltaTime = bd->Time > 0 ? (float)((double)(current_time - bd->Time) / frequency) : (float)(1.0f / 60.0f);
    bd->Time = current_time;
}

bool ImGui_ImplEq_AnyItemShown()
{
    ImGuiContext& ctx = *ImGui::GetCurrentContext();
    return ctx.WindowsActiveCount > 1 || ctx.BeginMenuDepth > 0 || ctx.BeginPopupStack.size() || ctx.OpenPopupStack.size();
}

bool ImGui_ImplEq_AnyWindowInFocus()
{
    ImGuiIO& io = ImGui::GetIO();
    return io.WantCaptureMouse || io.WantCaptureKeyboard;
}
