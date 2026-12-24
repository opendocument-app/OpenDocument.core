// `odr.chunks`, and what the other bundles ask of the chunks.

import type { ChunksLoadedDetail } from "../../page-api";
import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

export class ChunkCalls extends Part<Viewport> {
  start() {
    // `window.odr` has what the chunk scripts call there already
    const given = this.api.chunks;
    this.context.own(() => {
      this.api.chunks = given;
    });
    this.api.chunks = Object.assign({}, given, {
      // Loads every chunk without changing the selected page or viewport.
      // Resolves once all scripts have filled their chunks; rejects on failure.
      loadAll: () => {
        const pending = Array.from(
          this.owner.chunks.all,
          this.owner.chunks.load,
        );
        const notify = (detail: ChunksLoadedDetail) => {
          this.context.emit("onChunksLoaded", detail);
        };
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
      // Loads the chunk @p element is, or is in, without showing it. Resolves
      // once its script has filled it, at once where there is nothing to load.
      load: (element: Element) => {
        const chunk = element.closest(".odr-chunk");
        return chunk === null
          ? Promise.resolve()
          : this.owner.chunks.load(chunk);
      },
    });
    this.parts.chunkScripts = {
      // Puts the content of chunk @p index in, which its script states.
      fill: (index, html) => {
        const chunk = this.context.find(`[data-odr-chunk="${index}"]`);
        if (chunk === null) {
          return;
        }
        chunk.innerHTML = html;
        delete this.owner.texts.byKey[index];
        chunk.removeAttribute("data-odr-chunk-src");
        chunk.removeAttribute("data-odr-chunk-loading");
        chunk.dispatchEvent(
          new CustomEvent("odr-chunk-filled", { bubbles: true }),
        );
      },
      text: this.owner.texts.keepTexts,
    };
    this.parts.chunks = {
      show: (element) => {
        this.owner.seeker.interrupted();
        this.owner.turns.showElement(element);
      },
      pending: this.owner.texts.pendingChunks,
      observe: this.owner.chunks.observe,
    };
  }
}
