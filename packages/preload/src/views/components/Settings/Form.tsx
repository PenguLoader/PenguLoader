import { For, Match, Show, Switch } from 'solid-js';
import type { Field } from '@pengujs/types';

interface EntryLike {
  id: string;
  schema: Record<string, Field>;
  values: () => Record<string, unknown>;
  setValues: (patch: Record<string, unknown>) => void;
}

type FieldOf<T extends Field['type']> = Extract<Field, { type: T }>;

export function Form(props: { entry: EntryLike }) {
  const fieldList = () => Object.entries(props.entry.schema);
  return (
    <For each={fieldList()}>
      {([key, field]) => <FieldRow id={key} field={field} entry={props.entry} />}
    </For>
  );
}

function FieldRow(props: { id: string; field: Field; entry: EntryLike }) {
  const value = () => props.entry.values()[props.id];
  const setValue = (v: unknown) => props.entry.setValues({ [props.id]: v });

  return (
    <div class="pengu-settings-row">
      <Switch>
        <Match when={props.field.type === 'note'}>
          <div class="pengu-settings-text">{(props.field as FieldOf<'note'>).text}</div>
        </Match>
        <Match when={props.field.type === 'action'}>
          <ActionRow field={props.field as FieldOf<'action'>} />
        </Match>
        <Match when={props.field.type === 'boolean'}>
          <BooleanRow field={props.field as FieldOf<'boolean'>} value={value() as boolean} onChange={setValue} />
        </Match>
        <Match when={props.field.type === 'string'}>
          <StringRow field={props.field as FieldOf<'string'>} value={value() as string} onChange={setValue} />
        </Match>
        <Match when={props.field.type === 'number'}>
          <NumberRow field={props.field as FieldOf<'number'>} value={value() as number} onChange={setValue} />
        </Match>
        <Match when={props.field.type === 'select'}>
          <SelectRow field={props.field as FieldOf<'select'>} value={value() as string} onChange={setValue} />
        </Match>
      </Switch>
    </div>
  );
}

// The gold helper line the client puts under a setting.
function Hint(props: { text?: string }) {
  return (
    <Show when={props.text}>
      <p class="pengu-settings-subtitle">{props.text}</p>
    </Show>
  );
}

function Label(props: { label: string; description?: string }) {
  return (
    <>
      <div class="pengu-settings-text">{props.label}</div>
      <Hint text={props.description} />
    </>
  );
}

function ActionRow(props: { field: FieldOf<'action'> }) {
  return (
    <>
      <lol-uikit-flat-button-secondary class="pengu-settings-action" onClick={() => props.field.perform()}>
        {props.field.label}
      </lol-uikit-flat-button-secondary>
      <Hint text={props.field.description} />
    </>
  );
}

function BooleanRow(props: { field: FieldOf<'boolean'>; value: boolean; onChange: (v: boolean) => void }) {
  // The element toggles the slotted input and its own `checked` class.
  return (
    <>
      <lol-uikit-flat-checkbox class={props.value ? 'checked' : ''}>
        <input
          slot="input"
          type="checkbox"
          checked={props.value}
          onChange={(e) => props.onChange(e.currentTarget.checked)}
        />
        <label slot="label">{props.field.label}</label>
      </lol-uikit-flat-checkbox>
      <Hint text={props.field.description} />
    </>
  );
}

function StringRow(props: { field: FieldOf<'string'>; value: string; onChange: (v: string) => void }) {
  return (
    <>
      <Label label={props.field.label} description={props.field.description} />
      <Show
        when={props.field.multiline}
        fallback={
          <lol-uikit-flat-input class="pengu-settings-input">
            <input
              type="text"
              placeholder={props.field.placeholder}
              value={props.value ?? ''}
              onInput={(e) => props.onChange(e.currentTarget.value)}
            />
          </lol-uikit-flat-input>
        }
      >
        <lol-uikit-flat-textarea class="pengu-settings-input">
          <textarea
            placeholder={props.field.placeholder}
            rows={3}
            onInput={(e) => props.onChange(e.currentTarget.value)}
          >{props.value ?? ''}</textarea>
        </lol-uikit-flat-textarea>
      </Show>
    </>
  );
}

function NumberRow(props: { field: FieldOf<'number'>; value: number; onChange: (v: number) => void }) {
  const set = (raw: unknown) => {
    const n = Number(raw);
    if (!Number.isNaN(n)) props.onChange(n);
  };
  // The client's slider only does whole numbers; anything else gets the input.
  const slider = () => props.field.slider
    && [props.field.min ?? 0, props.field.max ?? 100, props.field.step ?? 1].every(Number.isInteger);
  return (
    <>
      <Label label={props.field.label} description={props.field.description} />
      <Show
        when={slider()}
        fallback={
          <lol-uikit-flat-input class="pengu-settings-input pengu-settings-input-number">
            <input
              type="number"
              min={props.field.min}
              max={props.field.max}
              step={props.field.step}
              value={props.value}
              onInput={(e) => set(e.currentTarget.value)}
            />
          </lol-uikit-flat-input>
        }
      >
        <lol-uikit-slider
          class="pengu-settings-slider"
          attr:min={props.field.min ?? 0}
          attr:max={props.field.max ?? 100}
          attr:step={props.field.step ?? 1}
          attr:value={props.value}
          on:change={(e: Event & { value: number }) => set(e.value)}
        />
      </Show>
    </>
  );
}

function SelectRow(props: { field: FieldOf<'select'>; value: string; onChange: (v: string) => void }) {
  return (
    <>
      <Label label={props.field.label} description={props.field.description} />
      <lol-uikit-framed-dropdown
        class="pengu-settings-dropdown"
        on:selected={(e: Event & { selected: HTMLElement }) => props.onChange(e.selected.dataset.value!)}
      >
        <For each={props.field.options}>
          {(opt) => (
            <lol-uikit-dropdown-option
              attr:slot="lol-uikit-dropdown-option"
              attr:data-value={opt.value}
              attr:selected={opt.value === props.value ? '' : null}
            >
              {opt.label}
            </lol-uikit-dropdown-option>
          )}
        </For>
      </lol-uikit-framed-dropdown>
    </>
  );
}
