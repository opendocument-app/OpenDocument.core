// The text of the chunks that have not loaded, for the search.

import { type PendingChunk, odr } from "../odr.ts";
import { chunks } from "./chunks.ts";

/// The text of a chunk that has not loaded.
interface ChunkText {
  text: string;
  folded: boolean;
}

/// A script of the search index, and who waits for it.
interface IndexScript {
  done: boolean;
  waiting: (() => void)[];
}

// The text of the chunks that have not loaded, by chunk key, which the
// scripts of the search index state (`lazy-loading.md` decision 4), folded
// where `search.js` is there to fold it. A script that failed has no text,
// and is not asked for again.
export const texts: Record<string, ChunkText | undefined> = {};
const indexes: Record<string, IndexScript> = {};

function loadIndex(source: string, then: () => void) {
  let state = indexes[source];
  if (state === undefined) {
    state = indexes[source] = { done: false, waiting: [] };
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
export function keepTexts(byKey: Record<string, string>) {
  const fold =
    typeof odr.foldSearchText === "function" ? odr.foldSearchText : null;
  for (const key in byKey) {
    if (!Object.prototype.hasOwnProperty.call(byKey, key)) {
      continue;
    }
    const chunk = document.querySelector(`[data-odr-chunk="${key}"]`);
    if (chunk !== null && chunk.hasAttribute("data-odr-chunk-src")) {
      texts[key] = {
        text: fold === null ? byKey[key] : fold(byKey[key]),
        folded: fold !== null,
      };
    }
  }
}

// The chunks that have not loaded, in document order, each with its text
// or null and whether that is folded, once the index scripts have loaded.
// The first chunk of a group names the script of the group, which is
// loaded only while a chunk of the group has not.
export function pendingChunks(then: (chunks: PendingChunk[]) => void) {
  const waiting: HTMLElement[] = [];
  const sources: string[] = [];
  let group: string | null = null;
  for (let i = 0; i < chunks.length; ++i) {
    group = chunks[i].getAttribute("data-odr-chunk-text") || group;
    if (chunks[i].hasAttribute("data-odr-chunk-src")) {
      waiting.push(chunks[i]);
      if (group !== null && sources.indexOf(group) === -1) {
        sources.push(group);
      }
    }
  }
  let left = sources.length + 1;
  function loaded() {
    if (--left > 0) {
      return;
    }
    then(
      waiting
        .filter((chunk) => chunk.hasAttribute("data-odr-chunk-src"))
        .map((chunk): PendingChunk => {
          const text = texts[chunk.getAttribute("data-odr-chunk")!];
          return text === undefined
            ? { chunk, text: null, folded: false }
            : { chunk, text: text.text, folded: text.folded };
        }),
    );
  }
  sources.forEach((source) => {
    loadIndex(source, loaded);
  });
  loaded();
}
