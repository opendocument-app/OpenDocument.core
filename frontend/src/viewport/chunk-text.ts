// The text of the chunks that have not loaded, for the search.

import { type PendingChunk } from "../odr.ts";
import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

/// The text of a chunk that has not loaded.
interface StatedText {
  text: string;
  folded: boolean;
}

/// A script of the search index, and who waits for it.
interface IndexScript {
  done: boolean;
  waiting: (() => void)[];
}

export class ChunkTexts extends Part<Viewport> {
  // The text of the chunks that have not loaded, by chunk key, which the
  // scripts of the search index state (`lazy-loading.md` decision 4), folded
  // where `search.js` is there to fold it. A script that failed has no text,
  // and is not asked for again.
  readonly byKey: Record<string, StatedText | undefined> = {};
  private readonly indexes: Record<string, IndexScript> = {};

  private loadIndex(source: string, then: () => void) {
    let state = this.indexes[source];
    if (state === undefined) {
      state = this.indexes[source] = { done: false, waiting: [] };
      const script = document.createElement("script");
      script.src = source;
      script.onload = script.onerror = function () {
        script.remove();
        state.done = true;
        state.waiting.forEach((waiting) => {
          waiting();
        });
        state.waiting = [];
      };
      document.head.appendChild(script);
    }
    if (state.done) {
      then();
    } else {
      state.waiting.push(then);
    }
  }

  // Keeps the text of the chunks that a script of the search index states
  // and that have not loaded since.
  readonly keepTexts = (stated: Record<string, string>) => {
    const fold = this.context.parts.fold || null;
    for (const key in stated) {
      if (!Object.prototype.hasOwnProperty.call(stated, key)) {
        continue;
      }
      const chunk = this.context.find(`[data-odr-chunk="${key}"]`);
      if (chunk !== null && chunk.hasAttribute("data-odr-chunk-src")) {
        this.byKey[key] = {
          text: fold === null ? stated[key] : fold(stated[key]),
          folded: fold !== null,
        };
      }
    }
  };

  // The chunks that have not loaded, in document order, each with its text
  // or null and whether that is folded, once the index scripts have loaded.
  // The first chunk of a group names the script of the group, which is
  // loaded only while a chunk of the group has not.
  readonly pendingChunks = (then: (chunks: PendingChunk[]) => void) => {
    const waiting: HTMLElement[] = [];
    const sources: string[] = [];
    let group: string | null = null;
    for (let i = 0; i < this.owner.chunks.all.length; ++i) {
      group =
        this.owner.chunks.all[i].getAttribute("data-odr-chunk-text") || group;
      if (this.owner.chunks.all[i].hasAttribute("data-odr-chunk-src")) {
        waiting.push(this.owner.chunks.all[i]);
        if (group !== null && sources.indexOf(group) === -1) {
          sources.push(group);
        }
      }
    }
    let left = sources.length + 1;
    const loaded = () => {
      if (--left > 0) {
        return;
      }
      then(
        waiting
          .filter((chunk) => chunk.hasAttribute("data-odr-chunk-src"))
          .map((chunk): PendingChunk => {
            const text = this.byKey[chunk.getAttribute("data-odr-chunk")!];
            return text === undefined
              ? { chunk, text: null, folded: false }
              : { chunk, text: text.text, folded: text.folded };
          }),
      );
    };
    sources.forEach((source) => {
      this.loadIndex(source, loaded);
    });
    loaded();
  };
}
