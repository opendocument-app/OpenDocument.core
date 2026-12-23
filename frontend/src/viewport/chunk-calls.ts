// `odr.chunks`.

import type { ChunksLoadedDetail } from "../../page-api";
import { odr } from "../odr.ts";
import { keepTexts, pendingChunks, texts } from "./chunk-text.ts";
import { chunks, load, observe } from "./chunks.ts";
import { interrupted } from "./seek.ts";
import { showElement } from "./turns.ts";

odr.chunks = {
  // Loads every chunk without changing the selected page or viewport.
  // Resolves once all scripts have filled their chunks; rejects on failure.
  loadAll() {
    const pending = Array.from(chunks, load);
    function notify(detail: ChunksLoadedDetail) {
      if (typeof odr.onChunksLoaded === "function") {
        odr.onChunksLoaded(detail);
      }
    }
    return Promise.all(pending).then(
      () => {
        notify({ success: true });
      },
      (error) => {
        notify({ success: false, message: error.message });
        throw error;
      },
    );
  },
  // Lays out the chunk that holds @p element, so it can be measured and
  // scrolled to, which no place held before undoes. Under `single`, its page
  // becomes the one shown.
  show(element) {
    interrupted();
    showElement(element);
  },
  // Loads the chunk @p element is, or is in, without showing it. Resolves
  // once its script has filled it, at once where there is nothing to load.
  load(element) {
    const chunk = element.closest(".odr-chunk");
    return chunk === null ? Promise.resolve() : load(chunk);
  },
  // Puts the content of chunk @p index in, which its script states.
  fill(index, html) {
    const chunk = document.querySelector(`[data-odr-chunk="${index}"]`);
    if (chunk === null) {
      return;
    }
    chunk.innerHTML = html;
    delete texts[index];
    chunk.removeAttribute("data-odr-chunk-src");
    chunk.removeAttribute("data-odr-chunk-loading");
    chunk.dispatchEvent(new CustomEvent("odr-chunk-filled", { bubbles: true }));
  },
  text: keepTexts,
  pending: pendingChunks,
  // Watches a chunk that a script added, as the view writes them.
  observe,
};
