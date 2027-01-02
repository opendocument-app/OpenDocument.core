// One reading, from `start` to its end: what is read next. The host has each
// utterance before the one ahead of it ends, so there is no gap.

import { Part } from "../lifecycle.ts";
import { Blocks } from "./blocks.ts";
import type { ReadAloud } from "./read-aloud.ts";
import { ReadBlock, Utterance } from "./utterances.ts";

/// The slide @p utterance is on, which a presentation reads one at a time. A
/// pdf page or a sheet is not in `.odr-pages`.
function slideOf(utterance: Utterance) {
  return utterance.block.owners[0].closest(
    ".odr-pages:not(.odr-pagination-column) > .odr-page",
  );
}

export class Reading extends Part<ReadAloud> {
  /// What the host speaks, null before the first and between two slides.
  current: Utterance | null = null;
  /// What follows it, null at the end and undefined while it is worked out.
  private next: Utterance | null | undefined = undefined;
  /// Whether `next` is on another slide, which waits for `skip`.
  private held = false;
  /// Whether the host is done with `current` while `next` is worked out.
  private due = false;
  /// Counts what is looked for; an answer to an earlier one is void.
  private search = 0;
  private readonly history: Utterance[] = [];
  private readonly continuous: boolean;
  private readonly blocks: Blocks;
  private readonly observer = new MutationObserver((records) =>
    this.edited(records),
  );

  constructor(owner: ReadAloud, root: Element, continuous: boolean) {
    super(owner);
    this.continuous = continuous;
    this.blocks = new Blocks(this.context, root);
    this.observer.observe(root, {
      subtree: true,
      childList: true,
      characterData: true,
    });
  }

  /// Starts at @p node, null for the start of the text.
  begin(node: Node | null) {
    this.speakFound(
      node === null ? this.blocks.after(null) : this.blocks.at(node),
    );
  }

  end() {
    ++this.search;
    this.current = null;
    this.observer.disconnect();
  }

  skip(): boolean {
    const left = this.current;
    // one on the next slide was not sent, and may have been edited since
    if (this.next && !(this.held && left !== null)) {
      if (left !== null) {
        this.history.push(left);
      }
      this.speak(this.next);
      return true;
    }
    if (left === null) {
      // still finding where to start
      return false;
    }
    this.speakFound(this.behind(left), left);
    return true;
  }

  back(): boolean {
    const back = this.history.pop();
    const at = back ?? this.current ?? this.next;
    if (!at) {
      // still finding where to start
      return false;
    }
    this.speakFound(
      back === undefined ? this.before(at) : this.asItReadsNow(back),
    );
    return true;
  }

  progress(id: string, begin: number, end: number): boolean {
    if (this.current !== null && this.next?.id === id) {
      // the host moved on before it said the last one was done
      this.advance();
    }
    const current = this.current;
    if (current === null || current.id !== id || current.stale) {
      return false;
    }
    current.word = [begin, end];
    this.owner.painting.schedule();
    this.owner.painting.follow(current, begin, end);
    return true;
  }

  done(id: string): boolean {
    if (this.current?.id !== id) {
      return false;
    }
    this.advance();
    return true;
  }

  /// An edit inside what is read takes its word highlight: the offsets the
  /// host reports count into the text as it was.
  private edited(records: MutationRecord[]) {
    [this.current, this.next].forEach((utterance) => {
      if (
        utterance?.block.owners.some((owner) =>
          records.some((record) => owner.contains(record.target)),
        )
      ) {
        utterance.stale = true;
        utterance.word = null;
        this.owner.painting.schedule();
      }
    });
  }

  private async behind(at: Utterance): Promise<Utterance | null> {
    if (!at.block.blankFrom(at.to)) {
      return new Utterance(at.block, at.to);
    }
    const block = await this.blocks.after(at.block);
    return block && new Utterance(block);
  }

  /// What is before @p at, which is read again where nothing is.
  private async before(at: Utterance): Promise<Utterance> {
    const block = await this.blocks.before(at.block.first);
    return block === null
      ? new Utterance(at.block, at.from)
      : new Utterance(block);
  }

  /// @p at with the edits since: what is left of its block from there, else all
  /// of it.
  private async asItReadsNow(at: Utterance): Promise<Utterance> {
    const first = at.block.first;
    const block =
      (this.blocks.holds(first) ? await this.blocks.at(first) : null) ??
      at.block;
    return new Utterance(block, block.blankFrom(at.from) ? 0 : at.from);
  }

  /// Speaks what @p found answers, or ends where that is null; does nothing
  /// where the host went elsewhere meanwhile. @p left goes on the history.
  private async speakFound(
    found: Promise<ReadBlock | Utterance | null>,
    left: Utterance | null = null,
  ) {
    const search = ++this.search;
    const next = await found;
    if (search !== this.search) {
      return;
    }
    if (next === null) {
      this.finish();
      return;
    }
    if (left !== null) {
      this.history.push(left);
    }
    this.speak(next instanceof ReadBlock ? new Utterance(next) : next);
  }

  /// Has the host speak @p utterance in place of all it has queued.
  private speak(utterance: Utterance) {
    const search = ++this.search;
    this.turnTo(utterance);
    this.send(utterance, true);
    // the host may have gone elsewhere, or stopped it
    if (search === this.search) {
      this.show(utterance);
    }
  }

  private turnTo(utterance: Utterance) {
    this.current = utterance;
    this.next = undefined;
    this.held = false;
    this.due = false;
  }

  private show(utterance: Utterance) {
    this.owner.painting.schedule();
    this.owner.painting.follow(utterance, 0, 1);
    // the page turned for it, where the host may have stopped it
    if (this.current === utterance) {
      this.prefetch(utterance);
    }
  }

  /// Works out what follows @p from and sends it, so the host has it queued
  /// before that ends.
  private async prefetch(from: Utterance) {
    const search = this.search;
    const next = await this.behind(from);
    if (search !== this.search || this.current !== from) {
      return;
    }
    this.next = next;
    if (next !== null) {
      const slide = this.continuous ? null : slideOf(next);
      this.held = slide !== null && slide !== slideOf(from);
      if (!this.held) {
        this.send(next, false);
      }
    }
    // the host may have gone elsewhere, or stopped it
    if (this.due && this.current === from) {
      this.advance();
    }
  }

  /// The current utterance is done: the next one, sent already, is spoken.
  private advance() {
    const next = this.next;
    if (next === undefined) {
      this.due = true;
      return;
    }
    if (next === null) {
      this.finish();
      return;
    }
    this.history.push(this.current!);
    if (!this.held) {
      this.turnTo(next);
      this.show(next);
      return;
    }
    this.current = null;
    this.owner.painting.clear();
    this.context.emit("onReadAloud", null);
  }

  private finish() {
    this.owner.stop();
    this.context.emit("onReadAloud", null);
  }

  private send(utterance: Utterance, flush: boolean) {
    this.context.emit("onReadAloud", {
      id: utterance.id,
      text: utterance.text,
      lang: utterance.lang,
      ...(flush ? { flush } : null),
    });
  }
}
