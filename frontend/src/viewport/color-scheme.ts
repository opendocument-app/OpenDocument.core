// The color scheme a host picks.

import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

export class ColorScheme extends Part<Viewport> {
  start() {
    // Overrides `prefers-color-scheme` for a `system` render; `null` restores it.
    // An Android webview reports the app's theme, not the reader's choice.
    this.api.setColorScheme = (scheme) => {
      const dark = "prefers-color-scheme: dark";
      // with those in the head, where the document is the page's
      const styles = this.context.outer.querySelectorAll<
        HTMLStyleElement | HTMLLinkElement
      >("style[media], link[media]");
      for (let i = 0; i < styles.length; ++i) {
        const style = styles[i];
        const media = style.getAttribute("data-odr-media") || style.media;
        if (media.indexOf(dark) < 0) {
          continue;
        }
        this.context.setAttribute(style, "data-odr-media", media);
        this.context.setAttribute(
          style,
          "media",
          scheme === "light" ? "not all" : scheme === "dark" ? "screen" : media,
        );
      }
    };
  }
}
