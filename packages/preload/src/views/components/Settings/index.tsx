import { Show, For, createMemo, onMount } from 'solid-js';
import {
  drawerState, listEntries, getEntry,
  register, open, close, list,
} from '../../lib/settings-store';
import { Form } from './Form';
import '../../lib/riot-settings';
import './Settings.scss';

function isEditable(el: Element | null): boolean {
  if (!el) return false;
  const tag = el.tagName;
  if (tag === 'INPUT' || tag === 'TEXTAREA') return true;
  return (el as HTMLElement).isContentEditable === true;
}

// Fallback only: plugin settings normally live in the client's own settings
// window (lib/riot-settings). This copy of that window, built from the same
// lol-uikit elements, is used when the client's one could not be hooked.
export function SettingsDrawer() {
  // Read `tick` so `<For>` re-runs `listEntries()` whenever the registry mutates.
  // The Map isn't reactive on its own; the tick is bumped from register/unregister.
  const entries = createMemo(() => (drawerState.tick, listEntries()));
  const active = createMemo(() =>
    (drawerState.tick, drawerState.activeId !== null ? getEntry(drawerState.activeId) : undefined),
  );

  onMount(() => {
    window.addEventListener('keydown', (e) => {
      if (drawerState.open && e.key === 'Escape' && !isEditable(document.activeElement)) {
        e.preventDefault();
        close();
      }
    });
  });

  return (
    <Show when={drawerState.open}>
      <div class="pengu-settings-overlay">
        <lol-uikit-full-page-backdrop class="pengu-settings-backdrop" onClick={close} />
        <lol-uikit-dialog-frame
          attr:frame="bordered"
          attr:orientation="bottom"
          class="pengu-settings-container"
        >
          <div class="pengu-settings-title-bar">
            <div class="pengu-settings-title">
              <span>Pengu</span>
              <Show when={active()}>
                {(e) => (
                  <>
                    <span class="pengu-settings-title-break">/</span>
                    <span class="pengu-settings-title-current">{e().name}</span>
                  </>
                )}
              </Show>
            </div>
          </div>

          <div class="pengu-settings-content">
            <div class="pengu-settings-navs">
              <lol-uikit-scrollable attr:overflow-masks="enabled" class="pengu-settings-nav-scroller">
                <div class="pengu-settings-nav-title">Plugins</div>
                <Show
                  when={entries().length > 0}
                  fallback={<div class="pengu-settings-nav-empty">No plugins have registered settings.</div>}
                >
                  <lol-uikit-navigation-bar attr:direction="down" attr:type="tabbed">
                    <For each={entries()}>
                      {(entry) => (
                        <lol-uikit-navigation-item
                          class="pengu-settings-nav"
                          attr:active={drawerState.activeId === entry.id ? 'true' : null}
                          onClick={() => open(entry.id)}
                        >
                          <div>{entry.name}</div>
                        </lol-uikit-navigation-item>
                      )}
                    </For>
                  </lol-uikit-navigation-bar>
                </Show>
              </lol-uikit-scrollable>
            </div>

            <lol-uikit-scrollable attr:overflow-masks="enabled" class="pengu-settings-options-scroller">
              <div class="pengu-settings-options">
                <Show
                  when={active()}
                  fallback={<div class="pengu-settings-text">Select a plugin to configure.</div>}
                >
                  {(e) => (
                    <>
                      <Show when={e().description}>
                        <div class="pengu-settings-row pengu-settings-text">{e().description}</div>
                      </Show>
                      <Form entry={e()} />
                    </>
                  )}
                </Show>
              </div>
            </lol-uikit-scrollable>
          </div>

          <div class="pengu-settings-footer">
            <lol-uikit-flat-button-group attr:type="window-popup" class="pengu-settings-close-container">
              <lol-uikit-flat-button class="pengu-settings-close-button" onClick={close}>
                Done
              </lol-uikit-flat-button>
            </lol-uikit-flat-button-group>
          </div>
        </lol-uikit-dialog-frame>
      </div>
    </Show>
  );
}

// Bind the public surface. `register` is the only generic-typed entry-point;
// the cast preserves its full type for plugin authors via @pengujs/types.
window.Settings = { register, open, close, list } as Settings;
