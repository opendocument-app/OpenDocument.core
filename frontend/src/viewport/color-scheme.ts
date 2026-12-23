// The color scheme a host picks.

import { odr } from "../odr.ts";

// Overrides `prefers-color-scheme` for a `system` render; `null` restores it.
// An Android webview reports the app's theme, not the reader's choice.
odr.setColorScheme = function (scheme) {
  const dark = "prefers-color-scheme: dark";
  const styles = document.querySelectorAll<HTMLStyleElement | HTMLLinkElement>(
    "style[media], link[media]",
  );
  for (let i = 0; i < styles.length; ++i) {
    const style = styles[i];
    const media = style.getAttribute("data-odr-media") || style.media;
    if (media.indexOf(dark) < 0) {
      continue;
    }
    style.setAttribute("data-odr-media", media);
    style.media =
      scheme === "light" ? "not all" : scheme === "dark" ? "screen" : media;
  }
};
