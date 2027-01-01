// `odr.readAloud`: what is read next, and where the voice is. The host
// speaks; the page walks its own text, a block at a time, and highlights
// what the host says it is at (`docs/design/read-aloud.md`).

import type {
  CurrentUtterance,
  ReadAloudOptions,
  Utterance as SentUtterance,
} from "../../page-api";
import { utteranceFrom } from "./utterances.ts";
import type { Utterance } from "./utterances.ts";
import { Installed } from "../lifecycle.ts";
import { Blocks } from "./blocks.ts";
import { Painting } from "./painting.ts";
import { ReadingStart, slideOf } from "./reading-start.ts";

interface Session {
  root: Element;
  continuous: boolean;
  current: Utterance | null;
  next: Utterance | null | undefined;
  nextSlide: Utterance | null;
  waiting: boolean;
  history: Utterance[];
  observer: MutationObserver;
}

function langOf(utterance: Utterance) {
  const owner = utterance.block.owners[0];
  const marked = owner === null ? null : owner.closest<HTMLElement>("[lang]");
  const lang = marked !== null ? marked.lang : document.documentElement.lang;
  return lang || null;
}

function message(utterance: Utterance, flush: boolean) {
  const detail: SentUtterance = {
    id: utterance.id,
    text: utterance.text,
    lang: langOf(utterance),
  };
  if (flush) {
    detail.flush = true;
  }
  return detail;
}

export class ReadAloud extends Installed {
  /// While reading: `root`, what is read; `current`, the utterance the host
  /// speaks; `next`, the one sent after it, null at the end and undefined
  /// while it is worked out; `nextSlide`, the first of the next slide, which
  /// waits for `next()`; `history`, what was read, for `previous()`.
  state: Session | null = null;
  private generation = 0;
  readonly blocks = new Blocks(this);
  readonly painting = new Painting(this);
  readonly readingStart = new ReadingStart(this);

  private send(detail: SentUtterance | null) {
    this.context.emit("onReadAloud", detail);
  }

  /// An edit inside what is read takes its word highlight: the offsets the
  /// host reports count into the text as it was.
  private readonly edited = (records: MutationRecord[]) => {
    if (this.state === null) {
      return;
    }
    [this.state.current, this.state.next].forEach((utterance) => {
      if (!utterance) {
        return;
      }
      for (const record of records) {
        const target = record.target;
        if (
          utterance.block.owners.some(
            (owner) =>
              owner !== null && (owner === target || owner.contains(target)),
          )
        ) {
          utterance.stale = true;
          utterance.word = null;
          this.painting.schedule();
          return;
        }
      }
    });
  };

  private breaksSlide(from: Utterance, to: Utterance) {
    return (
      !this.state!.continuous &&
      slideOf(to.block.owners[0]!) !== null &&
      slideOf(to.block.owners[0]!) !== slideOf(from.block.owners[0]!)
    );
  }

  /// Works out what follows the current utterance and sends it, so the
  /// host has it queued before the current one ends.
  private prefetch() {
    const state = this.state!;
    const token = this.generation;
    const from = state.current!;
    state.next = undefined;
    this.blocks.after(state.root, from).then((next) => {
      if (token !== this.generation || this.state?.current !== from) {
        return;
      }
      if (next !== null && this.breaksSlide(from, next)) {
        this.state.nextSlide = next;
        next = null;
      }
      this.state.next = next;
      if (next !== null) {
        this.send(message(next, false));
      }
      // the host may have stopped it
      if (this.state?.waiting) {
        this.advance();
      }
    });
  }

  /// The host speaks @p utterance now; @p flush, in place of what it has
  /// queued.
  private speak(utterance: Utterance, flush: boolean) {
    const state = this.state!;
    const token = ++this.generation;
    state.current = utterance;
    state.next = undefined;
    state.nextSlide = null;
    state.waiting = false;
    this.send(message(utterance, flush));
    if (token !== this.generation) {
      // the host went elsewhere, or stopped it
      return;
    }
    this.show();
  }

  private show() {
    this.painting.schedule();
    const utterance = this.state!.current!;
    this.painting.follow(
      this.painting.rangesOf(utterance, 0, Math.min(utterance.text.length, 1)),
    );
    // the page turned for it, where the host may have stopped it
    if (this.state?.current === utterance) {
      this.prefetch();
    }
  }

  /// The current utterance is done: the next one, sent already, is spoken.
  private advance() {
    const state = this.state!;
    if (state.next === undefined) {
      state.waiting = true;
      return;
    }
    state.waiting = false;
    state.history.push(state.current!);
    const next = state.next;
    if (next !== null) {
      state.current = next;
      state.next = undefined;
      this.show();
      return;
    }
    if (state.nextSlide !== null) {
      // the slide is read: the next waits for `next()`
      state.current = null;
      state.next = undefined;
      this.painting.clear();
      this.send(null);
      return;
    }
    this.finish();
  }

  private finish() {
    this.end();
    this.send(null);
  }

  private end() {
    ++this.generation;
    if (this.state !== null) {
      this.state.observer.disconnect();
    }
    this.state = null;
    this.painting.clear();
  }

  /// Speaks what @p found answers, or ends where that is null; does nothing
  /// where the host went elsewhere meanwhile. @p left goes on the history.
  private speakFound(
    found: Promise<Utterance | null>,
    left: Utterance | null = null,
  ) {
    const token = ++this.generation;
    found.then((next) => {
      if (token !== this.generation) {
        return;
      }
      if (next === null) {
        this.finish();
        return;
      }
      if (left !== null) {
        this.state!.history.push(left);
      }
      this.speak(next, true);
    });
  }

  private readonly begin = (
    from?: "selection" | "view" | "start",
    options?: ReadAloudOptions | null,
  ): true => {
    this.end();
    const root = this.readingStart.rootOf();
    this.state = {
      root,
      continuous: !!options?.continuous,
      current: null,
      next: undefined,
      nextSlide: null,
      waiting: false,
      history: [],
      observer: new MutationObserver(this.edited),
    };
    this.state.observer.observe(root, {
      subtree: true,
      childList: true,
      characterData: true,
    });
    const node =
      from === "start"
        ? null
        : ((from === "selection" ? this.readingStart.selected(root) : null) ??
          this.readingStart.firstInView(root));
    const found =
      node === null
        ? this.blocks.blockAfter(root, null)
        : this.blocks.blockAt(root, node);
    this.speakFound(
      found
        .then((block) => this.blocks.grow(root, block))
        .then((block) => (block === null ? null : utteranceFrom(block, 0))),
    );
    return true;
  };

  private readonly next = (): boolean => {
    const state = this.state;
    if (state === null) {
      return false;
    }
    const left = state.current;
    const ready = left === null ? state.nextSlide : state.next;
    if (ready) {
      if (left !== null) {
        state.history.push(left);
      }
      this.speak(ready, true);
      return true;
    }
    if (left === null) {
      // still finding where to start
      return false;
    }
    this.speakFound(this.blocks.after(state.root, left), left);
    return true;
  };

  private readonly previous = (): boolean => {
    const state = this.state;
    if (state === null) {
      return false;
    }
    const root = state.root;
    const back = state.history.pop();
    const at = back ?? state.current ?? state.nextSlide;
    if (at === null) {
      // still finding where to start
      return false;
    }
    const first = at.block.first;
    const found =
      back === undefined
        ? this.blocks.blockBefore(root, first)
        : // as the block reads now, an edit since included
          first.isConnected && root.contains(first)
          ? this.blocks.blockAt(root, first)
          : Promise.resolve(null);
    this.speakFound(
      found
        .then((block) => this.blocks.grow(root, block))
        .then((block) => {
          if (block === null) {
            return utteranceFrom(at.block, at.from);
          }
          // what is left of the block from there, else all of it
          const rest =
            back !== undefined && block.text.slice(at.from).trim() !== "";
          return utteranceFrom(block, rest ? at.from : 0);
        }),
    );
    return true;
  };

  private readonly progress = (
    id: string,
    begin: number,
    end: number,
  ): boolean => {
    if (this.state?.current && this.state.next?.id === id) {
      // the host moved on before it said the last one was done
      this.advance();
    }
    const utterance = this.state?.current;
    if (!utterance || utterance.id !== id || utterance.stale) {
      return false;
    }
    utterance.word = [begin, end];
    this.painting.schedule();
    this.painting.follow(this.painting.rangesOf(utterance, begin, end));
    return true;
  };

  private readonly done = (id: string): boolean => {
    const utterance = this.state?.current;
    if (!utterance || utterance.id !== id) {
      return false;
    }
    this.advance();
    return true;
  };

  private readonly current = (): CurrentUtterance | null => {
    const utterance = this.state?.current;
    return utterance ? { id: utterance.id, text: utterance.text } : null;
  };

  start() {
    this.painting.start();
    this.context.own(() => this.end());
    this.api.readAloud = {
      start: this.begin,
      next: this.next,
      previous: this.previous,
      stop: () => this.end(),
      progress: this.progress,
      done: this.done,
      current: this.current,
    };
  }
}
