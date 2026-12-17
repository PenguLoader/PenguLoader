import { Show } from 'solid-js';
import { render } from 'solid-js/web';
import { rcp } from '../../preload/rcp';
import { drawerState, getEntry, listEntries, riot } from './settings-store';
import { Form } from '../components/Settings/Form';

// =============================================================================
// Plugin settings inside the client's own settings window.
//
// Adds a "Pengu" group to the sidebar of rcp-fe-lol-settings with one page per
// plugin that called Settings.register(). It hooks three client plugins:
//
//   - rcp-fe-ember-libs  add our routes to the router and an empty template
//                        per route to the settings app, before it is built
//   - rcp-fe-lol-l10n    answer our title keys
//   - rcp-fe-lol-settings  register the group; show()/close() the window
//
// All of it is private Riot API, and two of the hooks sit on paths the whole
// client runs through (every Ember app's router, every translation lookup).
// So each wrapper does the client's own work first or last, untouched, and
// keeps ours inside a try/catch: when Riot changes something, Pengu's pages
// are what breaks, not the client. If a hook fails, `riot.open` is unset and
// Settings.open() falls back to Pengu's own window (components/Settings).
// =============================================================================

// ponytail: routes must exist before Riot builds its settings app, so pages
// are a fixed pool handed out as plugins register. Raise it if 32 runs out.
const SLOTS = 32;
const route = (slot: number) => `pengu-${slot}`;
const titleKey = (slot: number) => `pengu_slot_${slot}`;

const slots: (string | null)[] = Array(SLOTS).fill(null);   // slot → entry id
const group = { name: 'pengu', titleKey: 'pengu_title', capitalTitleKey: 'pengu_title_capital', categories: [] as any[] };

let api: any;     // rcp-fe-lol-settings, once the sidebar is ours to edit
let ember: any;
let shown = '';   // which slots the sidebar lists, as sync() last built it

const warn = (what: string, error?: unknown) =>
  console.warn(`[pengu] ${what}; using the Pengu settings window`, error ?? '');

// The slot a title key of ours names, or -1.
function slotOf(key: string): number {
  const match = /^pengu_slot_(\d+)$/.exec(key);
  return match ? Number(match[1]) : -1;
}

const isOurKey = (key: unknown): key is string =>
  key === group.titleKey || key === group.capitalTitleKey || (typeof key === 'string' && slotOf(key) >= 0);

function title(key: string): string {
  if (key === group.titleKey) return 'Pengu';
  if (key === group.capitalTitleKey) return 'PENGU';
  const id = slots[slotOf(key)];
  const entry = id ? getEntry(id) : undefined;
  return entry ? String(entry.name ?? entry.id).toUpperCase() : key;
}

// Give the settings window back to Riot as we found it.
function disable() {
  try {
    const groups: any[] = api?._modalManager?._registeredCategoryGroups;
    const at = Array.isArray(groups) ? groups.indexOf(group) : -1;
    if (at >= 0) {
      groups.splice(at, 1);
      api._modalManager._refreshCategoryGroups();
    }
  } catch { /* nothing more to undo */ }
  api = undefined;
  shown = '';
  riot.open = riot.close = riot.changed = undefined;
}

// Bring the slots, and the sidebar if it is ours yet, in line with the
// registry. Runs inside every Settings.register(), so it never throws.
function sync() {
  slots.forEach((id, i) => { if (id && !getEntry(id)) slots[i] = null; });
  for (const entry of listEntries()) {
    if (slots.includes(entry.id)) continue;
    const free = slots.indexOf(null);
    if (free < 0) { console.warn(`[pengu] no settings page left for "${entry.id}"`); break; }
    slots[free] = entry.id;
  }
  if (!api) return;

  // Rebuilding the sidebar sends the window back to its first page, so leave
  // it alone while the same slots are taken: a plugin that registers again
  // keeps its slot, and its open page redraws itself (see Page).
  // ponytail: a plugin that only changes its name keeps the old sidebar title
  // until the next plugin registers or unregisters.
  const taken = slots.map(id => (id ? 1 : 0)).join('');
  if (taken === shown) return;
  shown = taken;

  try {
    group.categories.length = 0;
    slots.forEach((id, slot) => {
      if (id) group.categories.push({
        name: route(slot), titleKey: titleKey(slot), routeName: route(slot), group,
        loginStatus: true, requireLogin: false, forceDisabled: false,
        computeds: ember.Object.create({ disabled: false }),
        isEnabled: () => true,
      });
    });

    // No plugins, no group: an empty heading would just be noise.
    const groups: any[] = api._modalManager._registeredCategoryGroups;
    const at = groups.indexOf(group);
    if (group.categories.length && at < 0) groups.splice(1, 0, group);
    if (!group.categories.length && at >= 0) groups.splice(at, 1);
    api._modalManager._refreshCategoryGroups();
  } catch (error) {
    warn('the client settings sidebar could not be updated', error);
    disable();
  }
}

function Page(props: { slot: number }) {
  // The registry is a plain Map; `tick` is bumped whenever it changes. Keyed,
  // so a plugin that registers again, or another plugin taking over the slot,
  // gets a form of its own rather than the one already on screen.
  const entry = () => (drawerState.tick, getEntry(slots[props.slot] ?? ''));
  return (
    <Show when={entry()} keyed>
      {(e) => (
        <>
          <Show when={e.description}>
            <div class="pengu-settings-row pengu-settings-text">{e.description}</div>
          </Show>
          <Form entry={e} />
        </>
      )}
    </Show>
  );
}

const PAGE = 'pengu-settings-page';

// Our templates are an empty <lol-uikit-scrollable class="pengu-settings-page
// pengu-slot-N">; fill it whenever the client puts one on screen.
function watchPages() {
  let mounted: Element | null = null;
  let dispose: (() => void) | undefined;

  const mount = (el: Element) => {
    if (el === mounted) return;
    dispose?.();
    mounted = el;
    const slot = Number(/pengu-slot-(\d+)/.exec(el.className)?.[1]);
    dispose = render(() => <Page slot={slot} />, el);
  };

  // The client changes its DOM all the time, so only what a change added is
  // searched, never the document.
  new MutationObserver((records) => {
    if (mounted && !mounted.isConnected) { dispose?.(); dispose = undefined; mounted = null; }
    for (const record of records) {
      for (const node of record.addedNodes) {
        if (!(node instanceof Element)) continue;
        const el = node.classList.contains(PAGE) ? node : node.querySelector(`.${PAGE}`);
        if (el) return mount(el);
      }
    }
  }).observe(document.body, { childList: true, subtree: true });

  const shown = document.querySelector(`.${PAGE}`);
  if (shown) mount(shown);
}

// Whether the router and the template builder are wrapped.
const emberHooked = new Promise<boolean>((resolve) => {
  rcp.postInit('rcp-fe-ember-libs', async (libs: any) => {
    try {
      ember = await libs.getEmber();

      const extend = ember.Router.extend;
      ember.Router.extend = function (this: any) {
        const router = extend.apply(this, arguments);
        try {
          router.map(function (this: any) {
            for (let slot = 0; slot < SLOTS; slot++) this.route(route(slot));
          });
        } catch (error) {
          warn('the settings routes could not be added', error);
        }
        return router;
      };

      const factory = await libs.getEmberApplicationFactory();
      const makeBuilder = factory.factoryDefinitionBuilder;
      factory.factoryDefinitionBuilder = function (this: any) {
        const builder = makeBuilder.apply(this, arguments);
        const build = builder.build;
        builder.build = function (this: any) {
          try {
            if (this.getName() === 'rcp-fe-lol-settings') {
              for (let slot = 0; slot < SLOTS; slot++) {
                this.addTemplate(route(slot), ember.HTMLBars.template({
                  id: `PenguSettings${slot}`,
                  meta: {},
                  block: JSON.stringify({
                    statements: [
                      ['open-element', 'lol-uikit-scrollable', []],
                      ['static-attr', 'class', `${PAGE} pengu-slot-${slot}`],
                      ['flush-element'],
                      ['close-element'],
                    ],
                    locals: [], named: [], yields: [], blocks: [], hasPartials: false,
                  }),
                }));
              }
            }
          } catch (error) {
            warn('the settings pages could not be added', error);
          }
          return build.apply(this, arguments);
        };
        return builder;
      };

      resolve(true);
    } catch (error) {
      warn('the client UI framework could not be hooked', error);
      resolve(false);
    }
  });
});

rcp.postInit('rcp-fe-lol-l10n', (l10n: any) => {
  try {
    const proto = Object.getPrototypeOf(l10n.tra());
    const get = proto?.get;
    if (typeof get !== 'function' || proto === Object.prototype) return;

    // Every translated string in the client is read through this.
    proto.get = function (this: any, key: unknown) {
      if (isOurKey(key)) {
        try { return title(key); } catch { /* fall through to Riot's answer */ }
      }
      return get.apply(this, arguments);
    };
  } catch (error) {
    warn('the settings titles could not be hooked', error);
  }
});

rcp.postInit('rcp-fe-lol-settings', async (settings: any) => {
  try {
    const manager = settings?._modalManager;
    const usable = (await emberHooked)
      && Array.isArray(manager?._registeredCategoryGroups)
      && typeof manager._refreshCategoryGroups === 'function'
      && typeof settings.show === 'function'
      && typeof settings.close === 'function';
    if (!usable) return warn('the client settings could not be hooked');

    api = settings;
    sync();
    if (!api) return;   // sync() gave up
    watchPages();

    riot.changed = sync;
    // Only when one of our pages is what the window shows: the user may have
    // the client's settings open on a page of Riot's.
    riot.close = () => {
      try {
        if (document.querySelector(`.${PAGE}`)) api.close();
      } catch (error) {
        console.warn('[pengu] the client settings did not close', error);
      }
    };
    riot.open = (id) => {
      const slot = slots.indexOf(id);
      if (slot < 0) return false;
      try {
        api.show(route(slot));
        return true;
      } catch (error) {
        warn('the client settings did not open', error);
        return false;
      }
    };
  } catch (error) {
    warn('the client settings could not be hooked', error);
    disable();
  }
});
