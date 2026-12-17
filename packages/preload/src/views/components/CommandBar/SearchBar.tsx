import { onMount } from 'solid-js';
import { useRoot } from './root';
import { _t } from '../../lib/i18n';

export function SearchBar() {
  let input!: HTMLInputElement;
  const { search, setSearch, setActiveIndex } = useRoot();

  onMount(() => {
    setSearch('');
    setActiveIndex(0);
    input.focus();
  });

  const onKeyDown = (e: KeyboardEvent) => {
    if (e.key === 'ArrowUp') {
      e.preventDefault();
    }
  };

  return (
    <lol-uikit-flat-input class="pengu-cmdbar-search">
      <input
        ref={input!}
        type="search" value={search()}
        onKeyDown={onKeyDown}
        onInput={e => setSearch(e.target.value)}
        onBlur={() => setTimeout(() => input.focus(), 50)}
        placeholder={_t('cmdbar_type_hint')} autocomplete="off" autocorrect="off" spellcheck={false}
      />
    </lol-uikit-flat-input>
  )
}