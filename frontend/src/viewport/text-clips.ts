// Text clips in a browser that draws them before their font is there.

import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

export class TextClips extends Part<Viewport> {
  // Chromium 91 keeps what a text clip drew before its font arrived, which is
  // nothing. Only a change inside the clip makes it draw again.
  private readonly redrawTextClips = () => {
    const clips = this.context.findAll("clipPath");
    for (let i = 0; i < clips.length; ++i) {
      const last = clips[i].lastElementChild;
      if (last !== null && last.localName === "text") {
        clips[i].appendChild(last);
      }
    }
  };

  startTextClips() {
    if (document.fonts && "addEventListener" in document.fonts) {
      document.fonts.ready.then(this.redrawTextClips);
      // a page that loads later brings fonts of its own
      this.context.listen(document.fonts, "loadingdone", this.redrawTextClips);
    }
  }
}
