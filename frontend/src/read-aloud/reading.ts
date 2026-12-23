// `odr.readAloud`: what is read next, and where the voice is. The host
// speaks; the page walks its own text, a block at a time, and highlights
// what the host says it is at (`docs/design/read-aloud.md`).

import { odr } from "../odr.ts";
import type { Utterance } from "../../page-api";
import { after, blockAfter, blockAt, blockBefore, grow } from "./blocks.ts";
import { clear, follow, rangesOf, schedule } from "./painting.ts";
import { part } from "./parts.ts";
import type { Part } from "./parts.ts";
import { firstInView, rootOf, selected, slideOf } from "./place.ts";

interface Reading {
  root: Element;
  continuous: boolean;
  current: Part | null;
  next: Part | null | undefined;
  held: Part | null;
  waiting: boolean;
  history: Part[];
  observer: MutationObserver;
}

/// While reading: `root`, what is read; `current`, the utterance the host
/// speaks; `next`, the one sent after it, null at the end and undefined
/// while it is worked out; `held`, the first of the next slide, which waits
/// for `next()`; `history`, what was read, for `previous()`.
export let state: Reading | null = null;
let generation = 0;

function send(detail: Utterance | null) {
  if (typeof odr.onReadAloud === "function") {
    odr.onReadAloud(detail);
  }
}

function langOf(utterance: Part) {
  const owner = utterance.block.owners[0];
  const marked = owner === null ? null : owner.closest<HTMLElement>("[lang]");
  const lang = marked !== null ? marked.lang : document.documentElement.lang;
  return lang || null;
}

function message(utterance: Part, flush: boolean) {
  const detail: Utterance = {
    id: utterance.id,
    text: utterance.text,
    lang: langOf(utterance),
  };
  if (flush) {
    detail.flush = true;
  }
  return detail;
}

/// An edit inside what is read takes its word highlight: the offsets the
/// host reports count into the text as it was.
function edited(records: MutationRecord[]) {
  if (state === null) {
    return;
  }
  [state.current, state.next].forEach((utterance) => {
    if (!utterance) {
      return;
    }
    for (let i = 0; i < records.length; ++i) {
      const target = records[i].target;
      if (
        utterance.block.owners.some(
          (owner) =>
            owner !== null && (owner === target || owner.contains(target)),
        )
      ) {
        utterance.stale = true;
        utterance.word = null;
        schedule();
        return;
      }
    }
  });
}

function breaksSlide(from: Part, to: Part) {
  return (
    !state!.continuous &&
    slideOf(to.block.owners[0]!) !== null &&
    slideOf(to.block.owners[0]!) !== slideOf(from.block.owners[0]!)
  );
}

/// Works out what follows the current utterance and sends it, so the
/// host has it queued before the current one ends.
function prefetch() {
  const token = generation;
  const from = state!.current!;
  state!.next = undefined;
  after(state!.root, from).then((next) => {
    if (token !== generation || state === null || state.current !== from) {
      return;
    }
    if (next !== null && breaksSlide(from, next)) {
      state.held = next;
      next = null;
    }
    state.next = next;
    if (next !== null) {
      send(message(next, false));
    }
    if (state.waiting) {
      advance();
    }
  });
}

/// The host speaks @p utterance now; @p flush, in place of what it has
/// queued.
function speak(utterance: Part, flush: boolean) {
  ++generation;
  state!.current = utterance;
  state!.next = undefined;
  state!.held = null;
  state!.waiting = false;
  send(message(utterance, flush));
  show();
  prefetch();
}

function show() {
  schedule();
  const utterance = state!.current!;
  follow(rangesOf(utterance, 0, Math.min(utterance.text.length, 1)));
}

/// The current utterance is done: the next one, sent already, is spoken.
function advance() {
  if (state!.next === undefined) {
    state!.waiting = true;
    return;
  }
  state!.waiting = false;
  state!.history.push(state!.current!);
  const next = state!.next;
  if (next !== null) {
    state!.current = next;
    state!.next = undefined;
    show();
    prefetch();
    return;
  }
  if (state!.held !== null) {
    // the slide is read: the next waits for `next()`
    const held = state!.held;
    state!.current = null;
    state!.next = undefined;
    clear();
    send(null);
    state!.held = held;
    return;
  }
  finish();
}

function finish() {
  end();
  send(null);
}

function end() {
  ++generation;
  if (state !== null) {
    state.observer.disconnect();
  }
  state = null;
  clear();
}

odr.readAloud = {
  /// Reads from @p from: `"selection"`, `"view"` or `"start"`. A
  /// selection falls back to the view. Of @p options, `continuous` reads
  /// on past the end of a slide rather than waiting for `next()`.
  start(from, options) {
    end();
    const root = rootOf();
    state = {
      root,
      continuous: !!(options && options.continuous),
      current: null,
      next: undefined,
      held: null,
      waiting: false,
      history: [],
      observer: new MutationObserver(edited),
    };
    state.observer.observe(root, {
      subtree: true,
      childList: true,
      characterData: true,
    });
    const token = ++generation;
    const node =
      from === "start"
        ? null
        : (from === "selection" ? selected(root) : null) || firstInView(root);
    const found = node === null ? blockAfter(root, null) : blockAt(root, node);
    found
      .then((block) => grow(root, block))
      .then((block) => {
        if (token !== generation) {
          return;
        }
        if (block === null) {
          finish();
          return;
        }
        speak(part(block, 0), true);
      });
    return true;
  },

  /// Skips to the next utterance, or to the next slide where one waits.
  next() {
    if (state === null) {
      return false;
    }
    if (state.current === null && state.held !== null) {
      speak(state.held, true);
      return true;
    }
    if (state.current === null) {
      // still finding where to start
      return false;
    }
    if (state.next) {
      state.history.push(state.current);
      speak(state.next, true);
      return true;
    }
    const token = ++generation;
    const from = state.current;
    after(state.root, from).then((next) => {
      if (token !== generation || state === null) {
        return;
      }
      if (next === null) {
        finish();
        return;
      }
      state.history.push(from);
      speak(next, true);
    });
    return true;
  },

  /// Goes back an utterance, before where reading started too.
  previous() {
    if (state === null) {
      return false;
    }
    const token = ++generation;
    const root = state.root;
    const back = state.history.pop();
    if (back !== undefined) {
      // as the block reads now, an edit since included
      const first = back.block.first;
      (first.isConnected && root.contains(first)
        ? blockAt(root, first)
        : Promise.resolve(null)
      )
        .then((block) => grow(root, block))
        .then((block) => {
          if (token !== generation || state === null) {
            return;
          }
          if (block === null) {
            speak(part(back.block, back.from), true);
            return;
          }
          // what is left of the block from there, else all of it
          const from =
            block.text.slice(back.from).trim() === "" ? 0 : back.from;
          speak(part(block, from), true);
        });
      return true;
    }
    const at = state.current || state.held;
    if (at === null) {
      return false;
    }
    blockBefore(root, at.block.first)
      .then((block) => grow(root, block))
      .then((block) => {
        if (token !== generation || state === null) {
          return;
        }
        speak(block === null ? part(at.block, at.from) : part(block, 0), true);
      });
    return true;
  },

  stop() {
    end();
  },

  /// The host: the voice is at `[begin, end)` of utterance @p id, in
  /// UTF-16 units of its text.
  progress(id, begin, end) {
    if (state === null) {
      return false;
    }
    if (
      state.current !== null &&
      state.current.id !== id &&
      state.next &&
      state.next.id === id
    ) {
      // the host moved on before it said the last one was done
      advance();
    }
    const utterance = state.current;
    if (utterance === null || utterance.id !== id || utterance.stale) {
      return false;
    }
    utterance.word = [begin, end];
    schedule();
    follow(rangesOf(utterance, begin, end));
    return true;
  },

  /// The host: utterance @p id was spoken to its end.
  done(id) {
    if (state === null || state.current === null || state.current.id !== id) {
      return false;
    }
    advance();
    return true;
  },

  /// The utterance spoken, `{id, text}`, or null.
  current() {
    return state === null || state.current === null
      ? null
      : { id: state.current.id, text: state.current.text };
  },
};
