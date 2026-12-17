#include "pengu.h"
#include "hook.h"
#include "v8_wrapper.h"
#include <unordered_map>
#include "include/capi/cef_app_capi.h"
#include "include/capi/cef_render_process_handler_capi.h"
#include "include/internal/cef_logging_internal.h"
#include "../utils/userinfo.h"

// RENDERER PROCESS ONLY.

static bool is_main_ = false;

extern V8HandlerFunctionEntry v8_DataStoreEntries[];
extern V8HandlerFunctionEntry v8_DirEntries[];
extern V8HandlerFunctionEntry v8_PluginFSEntries[];
extern V8HandlerFunctionEntry v8_HelperEntries[];
extern V8HandlerFunctionEntry v8_JsonWriteEntries[];

static std::vector<path> get_plugin_entries()
{
    std::vector<path> entries;
    auto plugins_dir = config::plugins_dir();

    /*
        plugins/
          |__@author
            |__plugin-1
              |__index.js       <-- by author plugin
          |__plugin-2
            |__index.js         <-- normal plugin
          |__plugin-3.js        <-- top-level plugin
    */

    if (file::is_dir(plugins_dir))
    {
        // Scan plugins dir.
        for (const auto &name : file::read_dir(plugins_dir))
        {
            auto ch1 = name.c_str()[0];

            // Skip name starts with underscore or dot.
            if (ch1 == '_' || ch1 == '.')
                continue;

            auto path = plugins_dir / name;

            if (file::is_file(path))
            {
                // Top-level JS file.
                if (name.string().ends_with(".js"))
                {
                    entries.push_back(name);
                }
            }
            else if (file::is_dir(path))
            {
                // Group by @author.
                if (ch1 == '@')
                {
                    for (const auto &subname : file::read_dir(path))
                    {
                        auto ch1 = subname.c_str()[0];
                        if (ch1 == '_' || ch1 == '.')
                            continue;

                        if (file::is_file(path / subname / "index.js"))
                        {
                            entries.push_back(name / subname / "index.js");
                        }
                    }
                }
                // Sub-folder with index.
                else if (file::is_file(path / "index.js"))
                {
                    entries.push_back(name / "index.js");
                }
            }
        }
    }

    return entries;
}

struct NativeV8Handler : CefRefCount<cef_v8handler_t>
{
    std::unordered_map<std::string, V8FunctionHandler> map_;

    NativeV8Handler() : CefRefCount(this)
    {
        cef_bind_method(NativeV8Handler, execute);
    }

private:
    int CALLBACK _execute(
        const cef_string_t* name,
        cef_v8value_t* object,
        size_t _argc,
        cef_v8value_t* const* _args,
        cef_v8value_t** retval,
        cef_string_t* exception)
    {
        cef_string_utf8_t func{""};
        cef_string_to_utf8(name->str, name->length, &func);

        bool handled = false;
        auto it = map_.find(func.str);

        if (it != map_.end())
        {
            int argc = static_cast<int>(_argc);
            auto args = reinterpret_cast<V8Value *const *>(_args);

            auto result = it->second(args, argc);
            if (result != nullptr)
                *retval = reinterpret_cast<cef_v8value_t *>(result);

            handled = true;
        }

        cef_string_utf8_clear(&func);
        return handled;
    }
};

static void ExposeNativeFunctions(V8Object *window)
{
    auto native = V8Object::create();
    auto handler = new NativeV8Handler();

    auto list = {
        v8_DataStoreEntries,
        v8_HelperEntries,
        v8_JsonWriteEntries,
        v8_DirEntries,
        v8_PluginFSEntries,
    };

    for (auto &entries : list) {
        for (auto entry = entries; entry->name; entry++) {
            handler->map_[entry->name] = entry->func;
            auto name = CefStr(entry->name);
            auto function = V8Value::function(&name, handler);
            native->set(&name, function, V8_PROPERTY_ATTRIBUTE_READONLY);
        }
    }

    window->set(&u"__native"_s, native, V8_PROPERTY_ATTRIBUTE_READONLY);
}

static void ExposeOsObject(V8Object *window)
{
    auto object = V8Object::create();

    object->set(&u"name"_s, V8Value::string(&CefStr(PLATFORM_NAME)), V8_PROPERTY_ATTRIBUTE_READONLY);
    object->set(&u"version"_s, V8Value::string(&CefStr(platform::get_os_version())), V8_PROPERTY_ATTRIBUTE_READONLY);
    object->set(&u"build"_s, V8Value::string(&CefStr(platform::get_os_build())), V8_PROPERTY_ATTRIBUTE_READONLY);

    window->set(&u"os"_s, object, V8_PROPERTY_ATTRIBUTE_READONLY);
}

static void LoadPlugins(V8Object *window)
{
    auto pengu = V8Object::create();

    // Pengu.version, set it later
    auto version = V8Value::string(&CefStr(""));
    pengu->set(&u"version"_s, version, V8_PROPERTY_ATTRIBUTE_NONE);

    // Pengu.superPotato
    auto superPotato = V8Value::boolean(config::options::super_potato());
    pengu->set(&u"superPotato"_s, superPotato, V8_PROPERTY_ATTRIBUTE_READONLY);

    // Pengu.autoUpdateCheck
    auto autoUpdateCheck = V8Value::boolean(config::options::auto_update_check());
    pengu->set(&u"autoUpdateCheck"_s, autoUpdateCheck, V8_PROPERTY_ATTRIBUTE_READONLY);

    // Pengu.useTransparency - read by window.Effect to warn instead of
    // silently no-op'ing when the window has no transparent surface.
    auto useTransparency = V8Value::boolean(config::options::use_transparency());
    pengu->set(&u"useTransparency"_s, useTransparency, V8_PROPERTY_ATTRIBUTE_READONLY);

    pengu->set(&u"isMac"_s,
#ifdef OS_MAC
        V8Value::boolean(true),
#else
        V8Value::boolean(false),
#endif
        V8_PROPERTY_ATTRIBUTE_READONLY);

    // Pengu.plugins
    auto entries = get_plugin_entries();
    auto pluginEntries = V8Array::create((int)entries.size());

    for (int index = 0; index < (int)entries.size(); index++)
    {
        auto entry = CefStr::from_path(entries[index]);
        auto value = V8Value::string(&entry);
        pluginEntries->set(index, value);
    }

    // array must add to parent objet after init.
    pengu->set(&u"plugins"_s, pluginEntries, V8_PROPERTY_ATTRIBUTE_READONLY);

    // Pengu.disabledPlugins
    auto disabledPlugins = CefStr(config::disabled_plugins());
    pengu->set(&u"disabledPlugins"_s, V8Value::string(&disabledPlugins), V8_PROPERTY_ATTRIBUTE_NONE);

    // Add Pengu to window.
    window->set(&u"Pengu"_s, pengu, V8_PROPERTY_ATTRIBUTE_READONLY);
}

// Execute the preload script synchronously in the main-frame V8 context.
//
// Uses cef_v8context_t::eval rather than cef_frame_t::execute_java_script —
// the former runs synchronously inside OnContextCreated, the latter posts the
// script as a renderer task that may be drained after HTML parsing has begun
// and inline classic <script> tags have already executed. Running synchronously
// here ensures Pengu's RCP wrap and global exposures are in place before any
// of LCUX's own scripts can dispatch riotPlugin.announce:* events.
//
// Note: top-level statements inside the preload IIFE run synchronously, but
// any dynamic import() calls inside still resolve asynchronously — that's the
// remaining gap load-hooks.ts papers over for late-load/DOMContentLoaded
// listener registrations.
static void ExecutePreloadScript(cef_v8context_t *context)
{
    cef_v8value_t *retval = nullptr;
    cef_v8exception_t *exception = nullptr;

#ifdef _DEBUG
    void *buffer; size_t length;

    // Resolve the preload against the *source* tree, not the loaded module.
    // A debug core.dll is deployed wherever `active` points — usually
    // app/Pengu.Windows/bin/Debug — so anything relative to module_dir()
    // resolves next to the deployed copy and finds nothing.
    //
    // __FILE__ is this file's path baked in at compile time, which is exactly
    // the repo it was built from. Debug-only, so a build-machine path in the
    // binary costs nothing; release embeds the bytes instead. Both build
    // systems force an absolute __FILE__ (CMake /FC, vcxproj UseFullPaths) —
    // MSBuild otherwise passes a relative source path and this would resolve
    // against the process CWD.
    //
    //   <repo>/core/src/renderer/renderer.cc -> <repo>
    path preload_path = path{ __FILE__ }
        .parent_path()      // core/src/renderer
        .parent_path()      // core/src
        .parent_path()      // core
        .parent_path()      // <repo>
        / "packages" / "preload" / "dist" / "preload.js";

    // Fall back to the old module-relative guess so a core built elsewhere and
    // dropped next to a checkout still finds something.
    if (!file::is_file(preload_path))
        preload_path = config::module_dir() / "../packages/preload/dist/preload.js";

    if (file::read_file(preload_path, &buffer, &length))
    {
        CefStr script((const char *)buffer, length);
        context->eval(context, &script,
            &u"https://plugins/@/preload"_s, 1, &retval, &exception);
        free(buffer);
    }
    else
    {
        // The debug build allocates a console; say why the client is about to
        // come up with no plugin runtime instead of failing silently.
        fprintf(stderr, "[pengu] preload not found, plugins will not load: %s\n",
            preload_path.string().c_str());
        fprintf(stderr, "[pengu] run: pnpm --filter @pengujs/preload build\n");
    }
#else
#   include "../../packages/preload/dist/preload.g.h"
    CefStr script{ (const char *)_preload_script, _preload_script_size };
    context->eval(context, &script, nullptr, 1, &retval, &exception);
#endif

    if (retval)    retval->base.release(&retval->base);
    if (exception)
    {
        // Say what the preload threw, scrubbed of `riot:<password>@`: an error
        // can quote the main page's URL. Goes to CEF's log (<LoL>\debug.log
        // when logging is on).
        CefScopedStr message{ exception->get_message(exception) };
        std::string line = "[pengu] the preload threw, line="
            + std::to_string(exception->get_line_number(exception))
            + ", message=" + userinfo::strip(message.to_utf8());
        cef_log("renderer.cc", __LINE__, 2 /* LOG_ERROR */, line.c_str());

        exception->base.release(&exception->base);
    }
}

static decltype(cef_render_process_handler_t::on_context_created) OnContextCreated;
static void CEF_CALLBACK Hooked_OnContextCreated(
    struct _cef_render_process_handler_t* self,
    struct _cef_browser_t* browser,
    struct _cef_frame_t* frame,
    struct _cef_v8context_t* context)
{
    CefScopedStr url = frame->get_url(frame);

    // Detect main page.
    if (is_main_ && url.startw("https://riot:") && url.endw("/index.html"))
    {
#if OS_WIN && _DEBUG
        // Open console window.
        AllocConsole();
        SetConsoleTitleA("League Client (main renderer process)");
        FILE *_fp; freopen_s(&_fp, "CONOUT$", "w", stdout);
#endif
        auto window = context->get_global(context);

        ExposeOsObject(reinterpret_cast<V8Object *>(window));
        ExposeNativeFunctions(reinterpret_cast<V8Object *>(window));
        LoadPlugins(reinterpret_cast<V8Object *>(window));
        ExecutePreloadScript(context);
    }

    OnContextCreated(self, browser, frame, context);
}

static decltype(cef_render_process_handler_t::on_context_released) OnContextReleased;
static void CEF_CALLBACK Hooked_OnContextReleased(
    struct _cef_render_process_handler_t* self,
    struct _cef_browser_t* browser,
    struct _cef_frame_t* frame,
    struct _cef_v8context_t* context)
{
    if (is_main_)
    {
    }

    OnContextReleased(self, browser, frame, context);
}

static decltype(cef_render_process_handler_t::on_browser_created) OnBrowserCreated;
static void CEF_CALLBACK Hooked_OnBrowserCreated(
    struct _cef_render_process_handler_t* self,
    struct _cef_browser_t* browser,
    struct _cef_dictionary_value_t* extra_info)
{
    // Detect main browser.
    is_main_ = extra_info && extra_info->has_key(extra_info, &u"is_main"_s);

    OnBrowserCreated(self, browser, extra_info);
}

static decltype(cef_render_process_handler_t::on_process_message_received) OnProcessMessageReceived;
static int CEF_CALLBACK Hooked_OnProcessMessageReceived(
    struct _cef_render_process_handler_t* self,
    struct _cef_browser_t* browser,
    struct _cef_frame_t* frame,
    cef_process_id_t source_process,
    struct _cef_process_message_t* message)
{
    if (is_main_ && source_process == PID_BROWSER)
    {
        // CefScopedStr msg = message->get_name(message);
    }

    return OnProcessMessageReceived(self, browser, frame, source_process, message);
}

static hook::Hook<decltype(&cef_execute_process)> CefExecuteProcess;
static int Hooked_CefExecuteProcess(const cef_main_args_t* args, cef_app_t* app, void* windows_sandbox_info)
{
    // Hook RenderProcessHandler.
    static auto Old_GetRenderProcessHandler = app->get_render_process_handler;
    app->get_render_process_handler = [](cef_app_t* self) -> cef_render_process_handler_t*
    {
        // Get default handler.
        auto handler = Old_GetRenderProcessHandler(self);

        // Hook OnContextCreated().
        OnContextCreated = handler->on_context_created;
        handler->on_context_created = Hooked_OnContextCreated;

        // // Hook OnContextReleased().
        // OnContextReleased = handler->on_context_released;
        // handler->on_context_released = Hooked_OnContextReleased;

        // Hook OnBrowserCreated().
        OnBrowserCreated = handler->on_browser_created;
        handler->on_browser_created = Hooked_OnBrowserCreated;

        // // Hook OnProcessMessageReceived().
        // OnProcessMessageReceived = handler->on_process_message_received;
        // handler->on_process_message_received = Hooked_OnProcessMessageReceived;

        return handler;
    };

    return CefExecuteProcess(args, app, windows_sandbox_info);
}

void HookRendererProcess()
{
    // Hook CefExecuteProcess().
    CefExecuteProcess.hook(LIBCEF_MODULE_NAME, "cef_execute_process", Hooked_CefExecuteProcess);
}