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
    // Find CefContext::GetBackgroundColor()
    auto func = reinterpret_cast<Fn>(dylib::find_memory(rladdr, pattern));

    if (func != nullptr)
    {
#if OS_WIN
        // Nothing of the original is wanted, so it is made to return zero,
        // which is what get_background_color answers.
        hook::return_zero((void *)func);
#elif OS_MAC
        static hook::Hook<Fn> GetBackgroundColor;
        GetBackgroundColor.hook(func, get_background_color);
#endif
    }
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
                dialog::alert("Pengu does not support your Client version.", "Pengu Loader");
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
            dialog::alert("Failed to load Chromium Embedded Framework.", "Pengu Loader");
        return false;
    }
}