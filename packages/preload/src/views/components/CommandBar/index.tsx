import { Show, onMount } from 'solid-js';
import { useRoot, VisualState } from './root';
import { SearchBar } from './SearchBar';
import { SearchResults } from './SearchResults';
import { Animator } from './Animator';
import './style.scss';

export function CommandBar() {

  const { hidden, setVisualState } = useRoot();

  onMount(() => {
    window.addEventListener('keydown', e => {
      if (e.ctrlKey && e.code === 'KeyK' && hidden()) {
        e.preventDefault();
        setVisualState(VisualState.AnimatingIn);
      }
    });
  });

  const backdropClick = () => {
    setVisualState(VisualState.AnimatingOut);
  };

  return (
    <Show when={!hidden()}>
      <div class="pengu-cmdbar-overlay">
        <lol-uikit-full-page-backdrop class="pengu-cmdbar-backdrop" onClick={backdropClick} />
        <div class="pengu-cmdbar-container">
          <Animator>
            <lol-uikit-dialog-frame attr:frame="bordered" class="pengu-cmdbar-panel">
              <div class="pengu-cmdbar-body">
                <SearchBar />
                <SearchResults />
              </div>
            </lol-uikit-dialog-frame>
          </Animator>
        </div>
      </div>
    </Show>
  )
}