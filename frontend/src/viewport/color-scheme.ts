// The color scheme a host picks.

import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

export class ColorScheme extends Part<Viewport> {
  start() {
    // Overrides `prefers-color-scheme` for a `system` render; `null` restores it.
    // An Android webview reports the app's theme, not the reader's choice.
    this.api.setColorScheme = (scheme) => {
      const dark = "prefers-color-scheme: dark";
      const styles = this.context.styles<HTMLStyleElement | HTMLLinkElement>(
        "style[media], link[media]",
      );
      styles.forEach((style) => {
        const media = style.getAttribute("data-odr-media") || style.media;
        if (media.indexOf(dark) < 0) {
          return;
        }
        this.context.setAttribute(style, "data-odr-media", media);
        this.context.setAttribute(
          style,
          "media",
          scheme === "light" ? "not all" : scheme === "dark" ? "screen" : media,
        );
      });
    };
  }
}
