import { Component, Show } from 'solid-js'
import { useConfig } from '~/lib/config'
import { CheckOption, OptionSet } from './templates'

export const TabClient: Component = () => {

  const { client } = useConfig()

  return (
    <div class="space-y-4">

      <p class="text-sm text-neutral-400">*These options work within the Client, restart it to take effect.</p>

      <OptionSet name="Hot Keys">
        <CheckOption
          caption="Enable hot keys"
          message="Allow Pengu to catch these hot keys when you press in the Client to perform functions below."
          checked={client.use_hotkeys()}
          onChange={client.use_hotkeys}
        />
        <div class="space-y-2 ml-8 aria-disabled:opacity-50" aria-disabled={!client.use_hotkeys()}>
          <div class="flex items-center space-x-2">
            <kbd class="px-2 py-0.5 rounded-sm text-xs bg-neutral-500/30">Ctrl Shift R</kbd>
            <p class="text-sm text-neutral-400">Reload the Client</p>
          </div>
          <div class="flex items-center space-x-2">
            <kbd class="px-2 py-0.5 rounded-sm text-xs bg-neutral-500/30">Ctrl Shift Enter</kbd>
            <p class="text-sm text-neutral-400">Restart the UX</p>
          </div>
          <div class="flex items-center space-x-2 aria-disabled:line-through" aria-disabled={!client.use_devtools()}>
            <kbd class="px-2 py-0.5 rounded-sm text-xs bg-neutral-500/30">Ctrl Shift I</kbd>
            <span>/</span>
            <kbd class="px-2 py-0.5 rounded-sm text-xs bg-neutral-500/30">F12</kbd>
            <p class="text-sm text-neutral-400">Open Chrome DevTools</p>
          </div>
        </div>
      </OptionSet>

      <OptionSet name="Tweaks">
        <CheckOption
          caption="Optimized Client"
          message="Disable some unnecessary background work under the Client, and keep it responsive while minimized. This option does not cause your connection issues."
          checked={client.optimized_client()}
          onChange={client.optimized_client}
        />
        <CheckOption
          caption="Super Potato Mode"
          message="Disable all animations and transitions, also reduce input lag from the Client."
          checked={client.super_potato()}
          onChange={client.super_potato}
        />
        <CheckOption
          caption="Silent Mode"
          message="Suppress all notifications and flashing foreground window when matchmaking found."
          checked={client.silent_mode()}
          onChange={client.silent_mode}
        />
        {/* Presented inverted: the config key is `use_logging` (positive,
            default true) so the file never carries a double negative, while
            the checkbox reads as the protection the user is switching on —
            the same shape as Silent Mode and Super Potato above, where a tick
            suppresses something. Checked here means use_logging = false. */}
        <CheckOption
          caption="Prevent Logging"
          message="Stop the Client writing debug.log beside LeagueClientUx.exe. It collects Chromium diagnostics along with anything the UX or a plugin prints to the console, which can include account details. Riot's own log files are not affected."
          checked={!client.use_logging()}
          onChange={(prevent) => client.use_logging(!prevent)}
        />
      </OptionSet>

      <OptionSet name="Appearance">
        <CheckOption
          caption="Window Transparency"
          message={window.isMac
            ? "Let the Client window render a transparent background, so plugins can apply vibrancy materials. Turn this off if the Client shows up black, flickering or blank."
            : "Let the Client window render a transparent background, so plugins can apply Mica, acrylic and blur effects. Turn this off if the Client shows up black, flickering or blank."}
          checked={client.use_transparency()}
          onChange={client.use_transparency}
        />
        {/* Windows only — on macOS the window shadow belongs to AppKit and
            Pengu has nothing to switch off, so the toggle would be dead. */}
        <Show when={!window.isMac}>
          <CheckOption
            caption="Window Decorations"
            message="Draw the native drop shadow around the Client window, and rounded corners on Windows 11."
            checked={client.use_decorations()}
            onChange={client.use_decorations}
          />
        </Show>
      </OptionSet>

      {/* Windows only — addresses Win32 PE-manifest, WH_MOUSE drag, and
          LCUX UI-thread polling quirks that do not exist on macOS. */}
      <Show when={!window.isMac}>
        <OptionSet name="High-Refresh-Rate Fixes">
          <CheckOption
            caption="Fix Windows OS Version & DirectComposition"
            message="Report the real Windows 10/11 version to Chromium and allow the DirectComposition swapchain window so hardware overlays and high-refresh presentation work properly."
            checked={client.fix_os_version()}
            onChange={client.fix_os_version}
          />
          <CheckOption
            caption="Native Window Dragging"
            message="Replace Riot's per-pixel WH_MOUSE MoveWindow drag loop with Windows' native DWM window drag for smooth high-refresh movement."
            checked={client.native_window_drag()}
            onChange={client.native_window_drag}
          />
          <CheckOption
            caption="Fix Main-Thread Polling Stutter"
            message="Eliminate the 10 ms busy-spin inside LCUX's 16 ms UI-thread timer that causes periodic stalls across both the Client and DevTools windows."
            checked={client.fix_remoting_poll()}
            onChange={client.fix_remoting_poll}
          />
        </OptionSet>
      </Show>

      <OptionSet name="Developer">
        <CheckOption
          caption="Developer Tools"
          message="Allow you to open Chrome DevTools to debug the UX and plugins."
          checked={client.use_devtools()}
          onChange={client.use_devtools}
        />
        <CheckOption
          caption="Insecure Mode"
          message="Disable all web security features like CORS and CSP."
          checked={client.insecure_mode()}
          onChange={client.insecure_mode}
        />
        <CheckOption
          caption="RiotClient API"
          message="Allow you to access RiotClient API via 'riotclient' domain."
          checked={client.use_riotclient()}
          onChange={client.use_riotclient}
        />
        <CheckOption
          caption="Allow Proxy"
          message="Allow the UX requests traffic through network proxy."
          checked={client.use_proxy()}
          onChange={client.use_proxy}
        />
      </OptionSet>

    </div>
  )
}