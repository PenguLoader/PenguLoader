#include "browser.h"
#include "../utils/userinfo.h"
#include <unordered_map>
#include "include/capi/cef_client_capi.h"
#include "include/capi/cef_urlrequest_capi.h"
#include "include/cef_version.h"

// BROWSER PROCESS ONLY.

#ifndef OS_WIN
#define VK_OEM_PLUS     0xBB
#define VK_OEM_MINUS    0xBD
#endif

static std::unordered_map<int, void *> devtools_map_{};

static void setup_devtools_window(void *handle)
{
#if OS_WIN
    HWND window = static_cast<HWND>(handle);
    HWND rclient = static_cast<HWND>(browser::window);

    // Copy window icon.
    HICON hicon = (HICON)SendMessageW(rclient, WM_GETICON, ICON_BIG, 0);
    SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)hicon);
    SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)hicon);

    // Ensure dark theme.
    if (window::is_dark_theme())
        window::set_theme(window, true);

    // Fix window content.
    RECT rc; GetClientRect(window, &rc);
    SetWindowPos(window, NULL, 0, 0,
        rc.right - 5, rc.bottom, SWP_NOMOVE | SWP_FRAMECHANGED);
#elif OS_MAC
    // TODO: fix window icon & title bar
#endif
}

struct DevToolsLifeSpan : CefRefCount<cef_life_span_handler_t>
{
    int parent_id_;

    DevToolsLifeSpan(int parent_id)
        : CefRefCount(this)
        , parent_id_(parent_id)
    {
        cef_bind_method(DevToolsLifeSpan, on_after_created);
        cef_bind_method(DevToolsLifeSpan, on_before_close);
    }

    void _on_after_created(cef_browser_t* browser)
    {
        auto host = browser->get_host(browser);

        // Save devtools handle.
        void *window = (void *)host->get_window_handle(host);
        devtools_map_.emplace(parent_id_, window);

        // Set initial zoom level
        double zoom_level = window::get_scaling(window) - 1.0;
        host->set_zoom_level(host, zoom_level);

        setup_devtools_window(window);
        host->base.release(&host->base);
        // CEF hands a callback its own reference to each object argument.
        browser->base.release(&browser->base);
    };

    void _on_before_close(cef_browser_t* browser)
    {
        // Remove devtools handle.
        devtools_map_.erase(parent_id_);
        browser->base.release(&browser->base);
    };
};

struct DevToolsKeyboardHandler : CefRefCount<cef_keyboard_handler_t>
{
    DevToolsKeyboardHandler() : CefRefCount(this)
    {
        cef_bind_method(DevToolsKeyboardHandler, on_pre_key_event);
    }

    int _on_pre_key_event(
        struct _cef_browser_t* browser,
        const struct _cef_key_event_t* event,
        cef_event_handle_t os_event,
        int* is_keyboard_shortcut)
    {
        bool handled = false;
        // Key-down only: the key-up (and char event) would zoom a second step.
        bool down = event->type == KEYEVENT_RAWKEYDOWN || event->type == KEYEVENT_KEYDOWN;

#if OS_MAC
        if (down && (event->modifiers & EVENTFLAG_COMMAND_DOWN))
#else
        if (down && (event->modifiers & EVENTFLAG_CONTROL_DOWN))
#endif
        {
            cef_browser_host_t *host = nullptr;

            if (event->windows_key_code == VK_OEM_PLUS)
            {
                host = browser->get_host(browser);
                host->set_zoom_level(host,
                    host->get_zoom_level(host) + 0.1);
            }
            else if (event->windows_key_code == VK_OEM_MINUS)
            {
                host = browser->get_host(browser);
                host->set_zoom_level(host,
                    host->get_zoom_level(host) - 0.1);
            }
            else if (event->windows_key_code == '0')
            {
                host = browser->get_host(browser);
                host->set_zoom_level(host,
                    window::get_scaling(host->get_window_handle(host)) - 1.0);
            }
#if OS_MAC  // Fix cut-copy-paste key bindings on macOS
            else if (event->windows_key_code == 'C' && event->focus_on_editable_field)
            {
                auto frame = browser->get_main_frame(browser);
                frame->copy(frame);
                frame->base.release(&frame->base);
                handled = true;
            }
            else if (event->windows_key_code == 'V' && event->focus_on_editable_field)
            {
                auto frame = browser->get_main_frame(browser);
                frame->paste(frame);
                frame->base.release(&frame->base);
                handled = true;
            }
            else if (event->windows_key_code == 'X' && event->focus_on_editable_field)
            {
                auto frame = browser->get_main_frame(browser);
                frame->cut(frame);
                frame->base.release(&frame->base);
                handled = true;
            }
#endif

            if (host != nullptr)
            {
                host->base.release(&host->base);
                handled = true;
            }
        }

        // Our own handler, nothing to forward to: CEF's reference to the
        // browser ends here.
        browser->base.release(&browser->base);
        return handled;
    };
};

struct DevToolsClient : CefRefCount<cef_client_t>
{
    int parent_id_;

    DevToolsClient(int parent_id)
        : CefRefCount(this)
        , parent_id_(parent_id)
    {
        cef_bind_method(DevToolsClient, get_life_span_handler);
        cef_bind_method(DevToolsClient, get_keyboard_handler);
    }

    cef_life_span_handler_t *_get_life_span_handler()
    {
        return new DevToolsLifeSpan(parent_id_);
    }

    cef_keyboard_handler_t *_get_keyboard_handler()
    {
        return new DevToolsKeyboardHandler();
    }
};

void browser::open_devtools(cef_browser_t *browser)
{
    if (!config::options::use_devtools())
        return;

    int browser_id = browser->get_identifier(browser);
    const auto &it = devtools_map_.find(browser_id);

    // Found existing devtools window.
    if (it != devtools_map_.end())
    {
        window::make_foreground(it->second);
    }
    else
    {
        auto host = browser->get_host(browser);
        auto hview = host->get_window_handle(host);

        cef_window_info_t wi{};
#if OS_WIN
        wi.ex_style = WS_EX_APPWINDOW;
        wi.style = WS_OVERLAPPEDWINDOW
            | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_VISIBLE;
#endif

        cef_rect_t *wrect;
#if CEF_VERSION_MAJOR >= 108
        wrect = &wi.bounds;
#else
        wrect = (cef_rect_t *)&wi.x;
#endif

        // position next to the client window
        window::get_rect(hview, &wrect->x, &wrect->y, &wrect->width, &wrect->height);
        wrect->x += 100;
        wrect->y += 100;

        // Built in a std::string: the URL has no length limit. Stripped of
        // `riot:<password>@`, which a window title must not show.
        std::string caption = "League Client DevTools - ";
        auto frame = browser->get_focused_frame(browser);
        CefScopedStr url{ frame->get_url(frame) };

        if (!url.empty())
            caption += userinfo::strip(url.to_utf8());
        else
            caption += "about:blank";
        wi.window_name = CefStr(caption).forward();

        cef_browser_settings_t settings{};
        host->show_dev_tools(host, &wi, new DevToolsClient(browser_id), &settings, nullptr);
        //                              ^--- We use new client to keep DevTools
        //                                   from being scaled by League Client (e.g 0.8, 1.6).

        frame->base.release(&frame->base);
        host->base.release(&host->base);
    }
}