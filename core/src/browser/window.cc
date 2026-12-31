#include "browser.h"
#include "hook.h"

cef_window_handle_t browser::window = NULL;

#if OS_WIN
static constexpr UINT WM_PENGU_START_DRAG = WM_APP + 0x501;

static HOOKPROC g_orig_mouse_hook = nullptr;
static bool g_in_riot_mouse_move = false;
static bool g_native_drag_pending = false;
static bool g_in_native_drag = false;
static bool g_suppress_riot_move = false;
static bool g_sent_drag_start_move = false;

static LRESULT CALLBACK Hooked_MouseHookProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (!g_orig_mouse_hook)
        return CallNextHookEx(nullptr, nCode, wParam, lParam);

    if (nCode >= 0 && (g_native_drag_pending || g_in_native_drag))
        return CallNextHookEx(nullptr, nCode, wParam, lParam);

    if (nCode >= 0 && wParam == WM_MOUSEMOVE)
    {
        g_in_riot_mouse_move = true;
        LRESULT res = g_orig_mouse_hook(nCode, wParam, lParam);
        g_in_riot_mouse_move = false;
        return res;
    }

    return g_orig_mouse_hook(nCode, wParam, lParam);
}

static HHOOK WINAPI Hooked_SetWindowsHookExW(int idHook, HOOKPROC lpfn, HINSTANCE hmod, DWORD dwThreadId)
{
    if (idHook == WH_MOUSE && lpfn != nullptr && config::options::native_window_drag())
    {
        g_orig_mouse_hook = lpfn;
        return SetWindowsHookExW(idHook, Hooked_MouseHookProc, hmod, dwThreadId);
    }

    return SetWindowsHookExW(idHook, lpfn, hmod, dwThreadId);
}

static BOOL WINAPI Hooked_MoveWindow(HWND hWnd, int X, int Y, int nWidth, int nHeight, BOOL bRepaint)
{
    if (hWnd != nullptr && hWnd == browser::window && config::options::native_window_drag())
    {
        if (g_suppress_riot_move || g_in_native_drag || g_native_drag_pending)
            return TRUE;

        // Riot's WH_MOUSE drag handler already validated top-bar hit-testing,
        // JS drag-enabled state, and non-zero pointer delta before calling MoveWindow.
        // Hand off to Windows' native DWM modal move loop instead of calling MoveWindow per pixel.
        if (g_in_riot_mouse_move && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0)
        {
            g_native_drag_pending = true;
            PostMessageW(hWnd, WM_PENGU_START_DRAG, 0, 0);
            return TRUE;
        }
    }

    return MoveWindow(hWnd, X, Y, nWidth, nHeight, bRepaint);
}

static hook::Hook<decltype(&ShowWindow)> Old_ShowWindow;
static BOOL WINAPI Hooked_ShowWindow(HWND hWnd, int nCmdShow)
{
    if (hWnd == browser::window
        && (nCmdShow == SW_SHOWNOACTIVATE || nCmdShow == SW_SHOW))
    {
        nCmdShow = SW_SHOWNA;
    }

    return Old_ShowWindow(hWnd, nCmdShow);
}

static hook::Hook<decltype(&SetWindowPos)> Old_SetWindowPos;
static BOOL WINAPI Hooked_SetWindowPos(HWND hWnd,
    HWND hWndInsertAfter, int X, int Y, int cx, int cy, UINT uFlags)
{
    if (hWnd == browser::window && hWndInsertAfter == HWND_TOPMOST)
    {
        return TRUE;
    }

    return Old_SetWindowPos(hWnd, hWndInsertAfter, X, Y, cx, cy, uFlags);
}

static WNDPROC Old_WndProc = nullptr;
static LRESULT Hooked_WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
        case WM_PENGU_START_DRAG:
        {
            g_native_drag_pending = false;

            if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0)
            {
                g_in_native_drag = true;
                g_sent_drag_start_move = false;
                ReleaseCapture();
                DefWindowProcW(hwnd, WM_SYSCOMMAND, SC_MOVE | HTCAPTION, 0);
                g_in_native_drag = false;

                RECT rc{};
                if (GetWindowRect(hwnd, &rc))
                    CallWindowProc(Old_WndProc, hwnd, WM_MOVE, 0, MAKELPARAM(rc.left, rc.top));
            }

            // Cleanly reset Riot's internal WH_MOUSE drag state without hardcoded offsets.
            if (g_orig_mouse_hook != nullptr)
            {
                MOUSEHOOKSTRUCT mhs{};
                GetCursorPos(&mhs.pt);
                mhs.hwnd = hwnd;
                mhs.wHitTestCode = HTCLIENT;

                g_suppress_riot_move = true;
                g_orig_mouse_hook(HC_ACTION, WM_LBUTTONUP, reinterpret_cast<LPARAM>(&mhs));
                g_suppress_riot_move = false;
            }
            return 0;
        }

        case WM_MOVE:
        {
            if (g_in_native_drag)
            {
                // Let Riot/CEF receive the first WM_MOVE (to dismiss open popups),
                // then avoid per-pixel notify_move_or_resize_started() overhead during drag.
                if (!g_sent_drag_start_move)
                {
                    g_sent_drag_start_move = true;
                    return CallWindowProc(Old_WndProc, hwnd, msg, wp, lp);
                }
                return DefWindowProcW(hwnd, msg, wp, lp);
            }
            break;
        }

        case WM_WINDOWPOSCHANGING:
        {
            if (config::options::silent_mode())
            {
                auto pos = reinterpret_cast<WINDOWPOS *>(lp);
                if (pos->hwndInsertAfter == HWND_TOPMOST)
                {
                    pos->hwndInsertAfter = NULL;
                    return TRUE;
                }
            }
            break;
        }
    }

    return CallWindowProc(Old_WndProc, hwnd, msg, wp, lp);
}

void browser::hook_native_drag()
{
    if (!config::options::native_window_drag())
        return;

    HMODULE exe = GetModuleHandleW(nullptr);
    dylib::patch_iat(exe, "USER32.dll", "SetWindowsHookExW", reinterpret_cast<void *>(&Hooked_SetWindowsHookExW));
    dylib::patch_iat(exe, "USER32.dll", "MoveWindow", reinterpret_cast<void *>(&Hooked_MoveWindow));
}

void browser::fix_remoting_poll()
{
    if (!config::options::fix_remoting_poll())
        return;

    // In LeagueClientUx.exe's 16ms UI-thread timer, Riot calls
    // RiotRemoting::Poll(client, timeout_ms=10, stop_early=false):
    //   45 33 C0              xor r8d, r8d         ; stop_early = false
    //   BA 0A 00 00 00        mov edx, 10          ; timeout_ms = 10
    //   49 8B 8E ?? ?? ?? ??  mov rcx, [r14+...]
    //   E8 ?? ?? ?? ??        call RiotRemoting_Poll
    //   90                    nop
    // Because ClientWebSocketTransport::Recv reads at most 1024 bytes per call,
    // loop 2 (bounded by timeout_ms=10) is required to drain multi-KB JSON frames
    // and bursts without falling behind. Passing stop_early=false, however, makes
    // loop 2 busy-spin non-blocking select(0) for the full ~9-10 ms even when the
    // socket is empty, stalling both RCLIENT and DevTools every 16 ms.
    // Patching `xor r8d, r8d` (45 33 C0) to `mov r8b, 1` (41 B0 01) passes
    // stop_early=true while preserving the 10 ms upper bound, so loop 2 drains
    // all available WebSocket data at full speed and breaks as soon as the socket
    // reports no more pending data.
    HMODULE exe = GetModuleHandleW(nullptr);
    const char *pattern = "45 33 C0 BA 0A 00 00 00 49 8B ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 90";
    auto match = static_cast<uint8_t *>(dylib::find_memory(exe, pattern));
    if (match != nullptr && match[0] == 0x45 && match[1] == 0x33 && match[2] == 0xC0)
    {
        DWORD old_protect = 0;
        if (VirtualProtect(match, 3, PAGE_EXECUTE_READWRITE, &old_protect))
        {
            match[0] = 0x41; // mov r8b, 1
            match[1] = 0xB0;
            match[2] = 0x01;
            VirtualProtect(match, 3, old_protect, &old_protect);
            FlushInstructionCache(GetCurrentProcess(), match, 3);
        }
    }
}
#endif

///
/// The window stacks on Windows look like:
///   RCLIENT                               <- Riot Client Window
///     CefBrowserWindow                    <- default window by CreateBrowser()
///       Chrome_WidgetWin_0                <- Chromium browser window
///         Chrome_RenderWidgetHostHWND
///         Intermediate D3D Window         <- Direct3D window
/// 
/// To obtain transparency effect like Electron,
/// just move the Chrome_WidgetWin_0 out of CefBrowserWindow
/// and to be the top-level child of RCLIENT.
///
/// On MacOS, just do nothing,
/// then use NSVisualEffectView API to handle that.
///
/// Two independent switches gate the cosmetics here:
///   `use_transparency` - the re-parent above, the CefContext::GetBackgroundColor
///     patch in libcef.cc, and the `Effect.apply` vibrancy API. All three are one
///     mechanism: without the patch the surface is opaque, and without the
///     re-parent there is no top-level surface for a backdrop to show through.
///   `use_decorations` - `enable_shadow` only, and Windows-only. On the WS_POPUP
///     RCLIENT this turns on DWM non-client rendering, which brings both the drop
///     shadow and Win11's default corner rounding. macOS has no equivalent.
///
/// Of the transparency call sites, only the re-parent is Windows-specific -
/// the libcef.cc patch and the vibrancy API both apply on macOS too.
///

void browser::setup_window(cef_browser_t *browser)
{
    if (browser::window) return;
    auto host = browser->get_host(browser);

#if OS_WIN
    // Get needed windows.
    HWND browserWin = host->get_window_handle(host);
    // Retrieve top-level window (RCLIENT).
    HWND rclient = browser::window = GetAncestor(browserWin, GA_ROOT);

    if (config::options::use_transparency())
    {
        HWND widgetWin = FindWindowExA(browserWin, NULL, "Chrome_WidgetWin_0", NULL);
        //HWND widgetHost = FindWindowExA(widgetWin, NULL, "Chrome_RenderWidgetHostHWND", NULL);

        // Ensure transparency effect.
        //   hide Chrome_RenderWidgetHostHWND
        //ShowWindow(widgetHost, SW_HIDE);
        //   hide CefBrowserWindow
        ShowWindow(browserWin, SW_HIDE);
        //   bring Chrome_WidgetWin_0 to top-level children
        SetParent(widgetWin, rclient);
    }
#elif OS_MAC
    browser::window = host->get_window_handle(host);
#endif

    // Not gated - the dark frame attribute is an input to both features rather
    // than part of either, and it is what tints a Win11 backdrop material.
    window::set_theme(browser::window, true);

    // `use_decorations` is Windows-only. On macOS `enable_shadow` is just
    // [window invalidateShadow] - a refresh, with nothing to switch off - so
    // honouring the key there would only drop that refresh for no gain.
#if OS_WIN
    if (config::options::use_decorations())
        window::enable_shadow(browser::window);
#elif OS_MAC
    window::enable_shadow(browser::window);
#endif

    if (config::options::silent_mode())
    {
#if OS_WIN
        // LCUX calls ShowWindow to show itself
        Old_ShowWindow.hook(&ShowWindow, Hooked_ShowWindow);
        // it calls SetWindowPos to make annoying topmost
        Old_SetWindowPos.hook(&SetWindowPos, Hooked_SetWindowPos);

        // note that post-game will not show the client window
#endif
    }

#if OS_WIN
    if (config::options::silent_mode() || config::options::native_window_drag())
    {
        // Hook WndProc to prevent external topmost (silent_mode) and/or drive
        // the native DWM window drag loop (native_window_drag).
        Old_WndProc = (WNDPROC)GetWindowLongPtr(browser::window, GWLP_WNDPROC);
        SetWindowLongPtr(browser::window, GWLP_WNDPROC, (LONG_PTR)Hooked_WndProc);
    }
#endif

    host->base.release(&host->base);
}