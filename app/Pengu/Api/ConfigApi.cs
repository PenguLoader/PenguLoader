using Pengu.Bridge;
using Pengu.Config;

namespace Pengu.Api;

/// <summary>
/// Bridge surface for the <c>config</c> file. Exposed as <c>window.pengu.config</c>.
///
/// <para>The hub's <c>lib/config.ts</c> mirrors <see cref="Read"/> into a
/// signal-driven cache and writes back via <see cref="Write"/> on every
/// setter. Round-trip preservation of unmodeled keys (e.g. the C++ core's
/// <c>debug_port</c>) is handled inside <see cref="ConfigStore"/>.</para>
/// </summary>
[JsInterop("config")]
public partial class ConfigApi
{
    private readonly ConfigStore _store;

    public ConfigApi(ConfigStore store) => _store = store;

    [JsInvokable]
    public Task<string> GetRoot() => Task.FromResult(_store.Directory);

    [JsInvokable]
    public Task<string> GetPath() => Task.FromResult(_store.Path);

    [JsInvokable]
    public Task<ConfigSnapshot> Read() => Task.FromResult(_store.Read());

    [JsInvokable]
    public Task Write(ConfigSnapshot patch)
    {
        // The hub reads config once and writes its whole copy back on every
        // settings change. The disabled-plugins list is not its to write:
        // PluginsApi.ToggleEnabled owns it, and the hub's copy is as old as
        // its last load, so taking it from the patch undid every toggle made
        // since.
        var current = _store.Read();
        _store.Write(patch with
        {
            App = patch.App with { DisabledPlugins = current.App.DisabledPlugins },
        });
        return Task.CompletedTask;
    }
}
