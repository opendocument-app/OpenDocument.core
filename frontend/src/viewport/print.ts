// What a print waits for.

import type { PrintReadyDetail } from "../../page-api";
import { odr } from "../odr.ts";
import { chunks, load } from "./chunks.ts";
import { body } from "./dom.ts";
import { timeLimit } from "./time-limit.ts";

// Lays out every chunk, and off screen the pages `single` hides, until the
// returned element is removed: a font loads once a layout asks for it.
function layOutAll(): HTMLStyleElement {
  const style = document.createElement("style");
  style.textContent =
    "@media screen{.odr-chunk{content-visibility:visible!important}" +
    "[data-odr-page-current] .odr-page:not(.odr-page-current){" +
    "display:block!important;position:fixed!important;left:-99999px!important}}";
  document.head.appendChild(style);
  void body.offsetHeight;
  return style;
}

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

// Loads what a print needs, as `beforeprint` cannot wait for it: every
// chunk, and the fonts and images of the page. Always resolves, and reports
// to `odr.onPrintReady`, at the latest after `timeout` milliseconds (30000):
// `{complete}`, false where a chunk did not load or the time ran out. An
// image or a font that fails to load does not count.
odr.preparePrint = function (options) {
  const all = Array.from(chunks);
  let layout: HTMLStyleElement | null = null;
  let over = false;
  let timer = 0;
  const loaded = Promise.all(
    all.map((chunk) =>
      load(chunk).then(
        () => true,
        () => false,
      ),
    ),
  ).then((results) => {
    if (over) {
      return false;
    }
    layout = layOutAll();
    const waits: Promise<unknown>[] = Array.from(
      document.querySelectorAll("img"),
      imageLoaded,
    );
    if (document.fonts && document.fonts.ready) {
      waits.push(document.fonts.ready);
    }
    return Promise.all(waits).then(() => results.indexOf(false) < 0);
  });
  const late = new Promise<boolean>((resolve) => {
    timer = setTimeout(resolve, timeLimit(options), false);
  });
  return Promise.race([loaded, late]).then((complete) => {
    clearTimeout(timer);
    over = true;
    if (layout !== null) {
      layout.remove();
    }
    const detail: PrintReadyDetail = { complete };
    if (typeof odr.onPrintReady === "function") {
      odr.onPrintReady(detail);
    }
    return detail;
  });
};
