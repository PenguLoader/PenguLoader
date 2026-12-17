import { Show } from 'solid-js';
import { render } from 'solid-js/web';
import { rcp } from '../../preload/rcp';
import { getEntry, listEntries, riot } from './settings-store';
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
// All of it is private Riot API. If any hook fails, `riot.open` stays unset
// and Settings.open() falls back to Pengu's own window (components/Settings).
// =============================================================================

// ponytail: routes must exist before Riot builds its settings app, so pages
// are a fixed pool handed out as plugins register. Raise it if 32 runs out.
const SLOTS = 32;
const route = (slot: number) => `pengu-${slot}`;
const titleKey = (slot: number) => `pengu_slot_${slot}`;

const slots: (string | null)[] = Array(SLOTS).fill(null);   // slot → entry id
const group = { name: 'pengu', titleKey: 'pengu_title', capitalTitleKey: 'pengu_title_capital', categories: [] as any[] };

let api: any;     // rcp-fe-lol-settings
let ember: any;

function title(key: string): string {
  if (key === group.titleKey) return 'Pengu';
  if (key === group.capitalTitleKey) return 'PENGU';
  const id = slots[Number(key.slice('pengu_slot_'.length))];
  return (id && getEntry(id)?.name.toUpperCase()) || key;
}

// Bring the slots, and the sidebar if it exists yet, in line with the registry.
function sync() {
  slots.forEach((id, i) => { if (id && !getEntry(id)) slots[i] = null; });
  for (const entry of listEntries()) {
    if (slots.includes(entry.id)) continue;
    const free = slots.indexOf(null);
    if (free < 0) { console.warn(`[pengu] no settings page left for "${entry.id}"`); break; }
    slots[free] = entry.id;
  }
  if (!api) return;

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
}

function Page(props: { slot: number }) {
  const entry = () => getEntry(slots[props.slot] ?? '');
  return (
    <Show when={entry()}>
      {(e) => (
        <>
          <Show when={e().description}>
            <div class="pengu-settings-row pengu-settings-text">{e().description}</div>
          </Show>
          <Form entry={e()} />
        </>
      )}
    </Show>
  );
}

// Our templates are an empty <lol-uikit-scrollable class="pengu-settings-page
// pengu-slot-N">; fill it whenever the client puts one on screen.
function watchPages() {
  let mounted: Element | null = null;
  let dispose: (() => void) | undefined;
  new MutationObserver(() => {
    if (mounted && !mounted.isConnected) { dispose?.(); mounted = null; }
    const el = document.querySelector('.pengu-settings-page');
    if (!el || el === mounted) return;
    dispose?.();
    mounted = el;
    const slot = Number(/pengu-slot-(\d+)/.exec(el.className)?.[1]);
    dispose = render(() => <Page slot={slot} />, el);
  }).observe(document.getElementById('lol-uikit-layer-manager-wrapper') ?? document.body, { childList: true, subtree: true });
}

rcp.postInit('rcp-fe-ember-libs', async (libs: any) => {
  ember = await libs.getEmber();

  const extend = ember.Router.extend;
  ember.Router.extend = function (this: any) {
    const router = extend.apply(this, arguments);
    router.map(function (this: any) {
      for (let slot = 0; slot < SLOTS; slot++) this.route(route(slot));
    });
    return router;
  };

  const factory = await libs.getEmberApplicationFactory();
  const makeBuilder = factory.factoryDefinitionBuilder;
  factory.factoryDefinitionBuilder = function (this: any) {
    const builder = makeBuilder.apply(this, arguments);
    const build = builder.build;
    builder.build = function (this: any) {
      if (this.getName() === 'rcp-fe-lol-settings') {
        for (let slot = 0; slot < SLOTS; slot++) {
          this.addTemplate(route(slot), ember.HTMLBars.template({
            id: `PenguSettings${slot}`,
            meta: {},
            block: JSON.stringify({
              statements: [
                ['open-element', 'lol-uikit-scrollable', []],
                ['static-attr', 'class', `pengu-settings-page pengu-slot-${slot}`],
                ['flush-element'],
                ['close-element'],
              ],
              locals: [], named: [], yields: [], blocks: [], hasPartials: false,
            }),
          }));
        }
      }
      return build.apply(this, arguments);
    };
    return builder;
  };
});

rcp.postInit('rcp-fe-lol-l10n', (l10n: any) => {
  const proto = Object.getPrototypeOf(l10n.tra());
  const get = proto.get;
  proto.get = function (this: any, key: unknown) {
    return typeof key === 'string' && key.startsWith('pengu_') ? title(key) : get.apply(this, arguments);
  };
});

rcp.postInit('rcp-fe-lol-settings', async (settings: any) => {
  await rcp.whenReady('rcp-fe-ember-libs');
  if (!ember || !Array.isArray(settings?._modalManager?._registeredCategoryGroups)) {
    console.warn('[pengu] could not hook the client settings; using the Pengu settings window');
    return;
  }
  api = settings;
  sync();
  watchPages();

  riot.changed = sync;
  riot.close = () => api.close();
  riot.open = (id) => {
    const slot = slots.indexOf(id);
    if (slot < 0) return false;
    api.show(route(slot));
    return true;
  };
});
