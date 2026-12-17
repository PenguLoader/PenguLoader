/// <reference types="vite/client" />
import 'solid-js';

// Riot's own UI elements (rcp-fe-lol-uikit). Registered by the client before
// we mount; use `attr:` for their attributes so Solid doesn't set properties.
declare module 'solid-js' {
  namespace JSX {
    interface IntrinsicElements {
      [tag: `lol-uikit-${string}`]: any;
    }
  }
}
