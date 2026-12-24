// What a print waits for.

import type { PrintReadyDetail } from "../../page-api";
import { timeLimit } from "./time-limit.ts";
import { Part, type Stop } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

function imageLoaded(image: HTMLImageElement): Promise<Event | void> {
  image.loading = "eager";
  return new Promise((resolve) => {
    if (image.complete) {
      resolve();
      return;
    }
    image.addEventListener("load", resolve, { once: true });
    image.addEventListener("error", resolve, { once: true });
  });
}

export class Print extends Part<Viewport> {
  // Lays out every chunk, and off screen the pages `single` hides, until the
  // returned element is removed: a font loads once a layout asks for it.
  private layOutAll(): HTMLStyleElement {
    const style = document.createElement("style");
    style.textContent =
      "@media screen{.odr-chunk{content-visibility:visible!important}" +
      "[data-odr-page-current] .odr-page:not(.odr-page-current){" +
      "display:block!important;position:fixed!important;left:-99999px!important}}";
    document.head.appendChild(style);
    void this.owner.body.offsetHeight;
    return style;
  }

  start() {
    // Loads what a print needs, as `beforeprint` cannot wait for it: every
    // chunk, and the fonts and images of the page. Always resolves, and reports
    // to `odr.onPrintReady`, at the latest after `timeout` milliseconds (30000):
    // `{complete}`, false where a chunk did not load or the time ran out. An
    // image or a font that fails to load does not count.
    this.api.preparePrint = (options) => {
      const all = Array.from(this.owner.chunks.all);
      let layout: HTMLStyleElement | null = null;
      let over = false;
      let stop: Stop;
      const loaded = Promise.all(
        all.map((chunk) =>
          this.owner.chunks.load(chunk).then(
            () => true,
            () => false,
          ),
        ),
      ).then((results) => {
        if (over) {
          return false;
        }
        layout = this.layOutAll();
        const waits: Promise<unknown>[] = Array.from(
          this.context.findAll<HTMLImageElement>("img"),
          imageLoaded,
        );
        if (document.fonts && document.fonts.ready) {
          waits.push(document.fonts.ready);
        }
        return Promise.all(waits).then(() => results.indexOf(false) < 0);
      });
      const late = new Promise<boolean>((resolve) => {
        const stopTimer = this.context.timeout(
          () => resolve(false),
          timeLimit(options),
        );
        stop = this.context.own(() => {
          stopTimer();
          resolve(false);
        });
      });
      return Promise.race([loaded, late]).then((complete) => {
        stop();
        over = true;
        if (layout !== null) {
          layout.remove();
        }
        const detail: PrintReadyDetail = { complete };
        this.context.emit("onPrintReady", detail);
        return detail;
      });
    };
  }
}
