// `odr.readAloud`: what is read next, and where the voice is. The host
// speaks; the page walks its own text, a block at a time, and highlights
// what the host says it is at (`docs/design/read-aloud.md`).

import type { Utterance } from "../../page-api";
import { part } from "./parts.ts";
import type { Spoken } from "./parts.ts";
import { slideOf } from "./place.ts";
import { Installed } from "../lifecycle.ts";
import { Blocks } from "./blocks.ts";
import { Painting } from "./painting.ts";
import { Place } from "./place.ts";

interface Session {
  root: Element;
  continuous: boolean;
  current: Spoken | null;
  next: Spoken | null | undefined;
  held: Spoken | null;
  waiting: boolean;
  history: Spoken[];
  observer: MutationObserver;
}

function langOf(utterance: Spoken) {
  const owner = utterance.block.owners[0];
  const marked = owner === null ? null : owner.closest<HTMLElement>("[lang]");
  const lang = marked !== null ? marked.lang : document.documentElement.lang;
  return lang || null;
}

function message(utterance: Spoken, flush: boolean) {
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

export class ReadAloud extends Installed {
  /// While reading: `root`, what is read; `current`, the utterance the host
  /// speaks; `next`, the one sent after it, null at the end and undefined
  /// while it is worked out; `held`, the first of the next slide, which waits
  /// for `next()`; `history`, what was read, for `previous()`.
  state: Session | null = null;
  private generation = 0;
  readonly blocks = new Blocks(this);
  readonly painting = new Painting(this);
  readonly place = new Place(this);

  private send(detail: Utterance | null) {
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
          this.painting.schedule();
          return;
        }
      }
    });
  };

  private breaksSlide(from: Spoken, to: Spoken) {
    return (
      !this.state!.continuous &&
      slideOf(to.block.owners[0]!) !== null &&
      slideOf(to.block.owners[0]!) !== slideOf(from.block.owners[0]!)
    );
  }

  /// Works out what follows the current utterance and sends it, so the
  /// host has it queued before the current one ends.
  private prefetch() {
    const token = this.generation;
    const from = this.state!.current!;
    this.state!.next = undefined;
    this.blocks.after(this.state!.root, from).then((next) => {
      if (
        token !== this.generation ||
        this.state === null ||
        this.state.current !== from
      ) {
        return;
      }
      if (next !== null && this.breaksSlide(from, next)) {
        this.state.held = next;
        next = null;
      }
      this.state.next = next;
      if (next !== null) {
        this.send(message(next, false));
      }
      // the host may have stopped it
      if (this.state !== null && this.state.waiting) {
        this.advance();
      }
    });
  }

  /// The host speaks @p utterance now; @p flush, in place of what it has
  /// queued.
  private speak(utterance: Spoken, flush: boolean) {
    const token = ++this.generation;
    this.state!.current = utterance;
    this.state!.next = undefined;
    this.state!.held = null;
    this.state!.waiting = false;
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
    if (this.state !== null && this.state.current === utterance) {
      this.prefetch();
    }
  }

  /// The current utterance is done: the next one, sent already, is spoken.
  private advance() {
    if (this.state!.next === undefined) {
      this.state!.waiting = true;
      return;
    }
    this.state!.waiting = false;
    this.state!.history.push(this.state!.current!);
    const next = this.state!.next;
    if (next !== null) {
      this.state!.current = next;
      this.state!.next = undefined;
      this.show();
      return;
    }
    if (this.state!.held !== null) {
      // the slide is read: the next waits for `next()`
      this.state!.current = null;
      this.state!.next = undefined;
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

  start() {
    this.painting.start();
    this.context.own(() => this.end());
    this.api.readAloud = {
      /// Reads from @p from: `"selection"`, `"view"` or `"start"`. A
      /// selection falls back to the view. Of @p options, `continuous` reads
      /// on past the end of a slide rather than waiting for `next()`.
      start: (from, options) => {
        this.end();
        const root = this.place.rootOf();
        this.state = {
          root,
          continuous: !!(options && options.continuous),
          current: null,
          next: undefined,
          held: null,
          waiting: false,
          history: [],
          observer: new MutationObserver(this.edited),
        };
        this.state.observer.observe(root, {
          subtree: true,
          childList: true,
          characterData: true,
        });
        const token = ++this.generation;
        const node =
          from === "start"
            ? null
            : (from === "selection" ? this.place.selected(root) : null) ||
              this.place.firstInView(root);
        const found =
          node === null
            ? this.blocks.blockAfter(root, null)
            : this.blocks.blockAt(root, node);
        found
          .then((block) => this.blocks.grow(root, block))
          .then((block) => {
            if (token !== this.generation) {
              return;
            }
            if (block === null) {
              this.finish();
              return;
            }
            this.speak(part(block, 0), true);
          });
        return true;
      },

      /// Skips to the next utterance, or to the next slide where one waits.
      next: () => {
        if (this.state === null) {
          return false;
        }
        if (this.state.current === null && this.state.held !== null) {
          this.speak(this.state.held, true);
          return true;
        }
        if (this.state.current === null) {
          // still finding where to start
          return false;
        }
        if (this.state.next) {
          this.state.history.push(this.state.current);
          this.speak(this.state.next, true);
          return true;
        }
        const token = ++this.generation;
        const from = this.state.current;
        this.blocks.after(this.state.root, from).then((next) => {
          if (token !== this.generation || this.state === null) {
            return;
          }
          if (next === null) {
            this.finish();
            return;
          }
          this.state.history.push(from);
          this.speak(next, true);
        });
        return true;
      },

      /// Goes back an utterance, before where reading started too.
      previous: () => {
        if (this.state === null) {
          return false;
        }
        const token = ++this.generation;
        const root = this.state.root;
        const back = this.state.history.pop();
        if (back !== undefined) {
          // as the block reads now, an edit since included
          const first = back.block.first;
          (first.isConnected && root.contains(first)
            ? this.blocks.blockAt(root, first)
            : Promise.resolve(null)
          )
            .then((block) => this.blocks.grow(root, block))
            .then((block) => {
              if (token !== this.generation || this.state === null) {
                return;
              }
              if (block === null) {
                this.speak(part(back.block, back.from), true);
                return;
              }
              // what is left of the block from there, else all of it
              const from =
                block.text.slice(back.from).trim() === "" ? 0 : back.from;
              this.speak(part(block, from), true);
            });
          return true;
        }
        const at = this.state.current || this.state.held;
        if (at === null) {
          return false;
        }
        this.blocks
          .blockBefore(root, at.block.first)
          .then((block) => this.blocks.grow(root, block))
          .then((block) => {
            if (token !== this.generation || this.state === null) {
              return;
            }
            this.speak(
              block === null ? part(at.block, at.from) : part(block, 0),
              true,
            );
          });
        return true;
      },

      stop: () => {
        this.end();
      },

      /// The host: the voice is at `[begin, end)` of utterance @p id, in
      /// UTF-16 units of its text.
      progress: (id, begin, end) => {
        if (this.state === null) {
          return false;
        }
        if (
          this.state.current !== null &&
          this.state.current.id !== id &&
          this.state.next &&
          this.state.next.id === id
        ) {
          // the host moved on before it said the last one was done
          this.advance();
        }
        const utterance = this.state === null ? null : this.state.current;
        if (utterance === null || utterance.id !== id || utterance.stale) {
          return false;
        }
        utterance.word = [begin, end];
        this.painting.schedule();
        this.painting.follow(this.painting.rangesOf(utterance, begin, end));
        return true;
      },

      /// The host: utterance @p id was spoken to its end.
      done: (id) => {
        if (
          this.state === null ||
          this.state.current === null ||
          this.state.current.id !== id
        ) {
          return false;
        }
        this.advance();
        return true;
      },

      /// The utterance spoken, `{id, text}`, or null.
      current: () => {
        return this.state === null || this.state.current === null
          ? null
          : { id: this.state.current.id, text: this.state.current.text };
      },
    };
  }
}
