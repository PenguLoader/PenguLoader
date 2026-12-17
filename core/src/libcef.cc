#include "pengu.h"
#include "hook.h"
#include "include/cef_version.h"

// CefContext::GetBackgroundColor()
static cef_color_t get_background_color(void *rcx, cef_browser_settings_t *, cef_state_t)
{
    return 0; // SK_ColorTRANSPARENT
}

static void fix_browser_background(const void *rladdr)
{
#if OS_WIN
    const char *pattern = "41 83 F8 01 74 0B 41 83 F8 02 75 0A 45 31 C0";
#elif OS_MAC
    const char *pattern = "55 48 89 E5 83 FA 01 74 ?? 83 FA 02 75 ??";
#endif
    using Fn = decltype(&get_background_color);
    static hook::Hook<Fn> GetBackgroundColor;
    // Find CefContext::GetBackgroundColor()
    auto func = reinterpret_cast<Fn>(dylib::find_memory(rladdr, pattern));

    if (func != nullptr)
        GetBackgroundColor.hook(func, get_background_color);
}

// On Windows this runs inside DllMain, under the loader lock: a modal box
// there would block every thread that loads a DLL until the user answers it.
// A new thread only starts running once DllMain has returned, so the box
// shows after attach instead.
static void alert_later(const char *message)
{
#if OS_WIN
    HANDLE thread = CreateThread(nullptr, 0, [](LPVOID text) -> DWORD {
        dialog::alert(static_cast<const char *>(text), "Pengu Loader");
        return 0;
    }, (LPVOID)message, 0, nullptr);

    if (thread != NULL)
        CloseHandle(thread);
#else
    dialog::alert(message, "Pengu Loader");
#endif
}

bool check_libcef_version(bool is_browser)
{
    void *libcef = dylib::find_lib(LIBCEF_MODULE_NAME);

    if (libcef != nullptr)
    {
        auto get_version = reinterpret_cast<decltype(&cef_version_info)>(dylib::find_proc(libcef, "cef_version_info"));

        // Check CEF version
        if (get_version == nullptr || get_version(0) != CEF_VERSION_MAJOR)
        {
            if (is_browser)
                alert_later("Pengu does not support your Client version.");
            return false;
        }

        // Half of the transparency mechanism (the other half is the window
        // re-parent in browser/window.cc) - skipping the patch leaves CEF's
        // default opaque white, which is the whole point of the opt-out.
        if (is_browser && config::options::use_transparency())
            fix_browser_background((const void *)get_version);

        return true;
    }
    else
    {
        if (is_browser)
            alert_later("Failed to load Chromium Embedded Framework.");
        return false;
    }
}