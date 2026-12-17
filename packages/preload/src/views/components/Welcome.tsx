import { Show, createSignal } from 'solid-js';
import { _t } from '../lib/i18n';
import './Welcome.scss';

export function Welcome() {

  const welcome = window.DataStore?.get<boolean>('pengu-welcome', true) !== false;
  const [visible, show] = createSignal(welcome);

  const dontShowCheck = (e: Event & { currentTarget: HTMLInputElement }) => {
    window.DataStore?.set('pengu-welcome', !e.currentTarget.checked);
  };

  const hide = () => {
    show(false);
  };

  // if (!welcome) {
  //   onMount(() => {
  //     toast.success(_t('active_status'), {
  //       position: 'bottom-left',
  //       duration: 7000
  //     });
  //   });
  // }

  // Built from the client's own dialog, checkbox and button elements.
  return (
    <Show when={visible()}>
      <div class="pengu-welcome">
        <lol-uikit-full-page-backdrop class="pengu-welcome-backdrop" />
        <lol-uikit-dialog-frame attr:frame="bordered" attr:orientation="bottom" class="pengu-welcome-modal">
          <div class="pengu-welcome-body">
            <img src="/lol-game-data/assets/v1/profile-icons/4216.jpg" class="pengu-welcome-logo" alt="" />
            <h3 class="pengu-welcome-title">Pengu Loader</h3>
            <div class="pengu-welcome-msg">{_t('welcome_msg')}</div>
            <div class="pengu-welcome-links">
              <a href="https://chat.pengu.lol/" target="_blank" rel="noreferrer">Discord</a>
              <a href="https://pengu.lol/" target="_blank" rel="noreferrer">pengu.lol</a>
              <a href="https://github.com/PenguLoader/PenguLoader/" target="_blank" rel="noreferrer">GitHub</a>
            </div>
            <lol-uikit-flat-checkbox class="pengu-welcome-checkbox">
              <input slot="input" type="checkbox" onChange={dontShowCheck} />
              <label slot="label">{_t('dont_show_again')}</label>
            </lol-uikit-flat-checkbox>
          </div>
          <div class="pengu-welcome-footer">
            <lol-uikit-flat-button-group attr:type="window-popup" class="pengu-welcome-ok-container">
              <lol-uikit-flat-button class="pengu-welcome-ok" onClick={hide}>Okay</lol-uikit-flat-button>
            </lol-uikit-flat-button-group>
          </div>
        </lol-uikit-dialog-frame>
      </div>
    </Show>
  )
}
