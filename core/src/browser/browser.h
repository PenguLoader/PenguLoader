#pragma once

#include "pengu.h"

#include "include/capi/cef_browser_capi.h"
#include "include/capi/cef_frame_capi.h"
#include "include/capi/cef_request_context_capi.h"

namespace browser
{
    extern cef_window_handle_t window;
    void setup_window(cef_browser_t *browser);
#if OS_WIN
    void hook_native_drag();
    void fix_remoting_poll();
#endif

    void open_devtools(cef_browser_t *browser);

    void register_riotclient_domain(cef_request_context_t *ctx);
    void set_riotclient_credentials(const char *port, const char *token);

    void register_plugins_domain(cef_request_context_t *ctx);
}
