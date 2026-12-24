// The style of the runs a range covers, and the mark that waits at the caret
// for the next typed text.

import {
  coversOnlyText,
  isCollapsed,
  paragraphsBetween,
  samePlace,
} from "./caret.ts";
import type { Place, RunPlace, Span } from "./caret.ts";
import { properties } from "./format.ts";
import { paragraphOf, runsOf } from "./model.ts";
import { copyKey } from "./styles.ts";
import type { ShownTextStyle, TextStyle } from "./styles.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

/// A collapsed range grown to the word the caret sits in, as Word does;
/// null at a word boundary. A range that is not collapsed is itself.
export function wordAround(at: Span): Span | null {
  if (at.start.run !== at.end.run || at.start.offset !== at.end.offset) {
    return at;
  }
  const place = at.start;
  if (place.run === null) {
    return null;
  }
  const text = place.run.textContent;
  let from = place.offset;
  let to = place.offset;
  if (
    from <= 0 ||
    to >= text.length ||
    /\s/.test(text[from - 1]) ||
    /\s/.test(text[to])
  ) {
    return null;
  }
  while (from > 0 && !/\s/.test(text[from - 1])) {
    --from;
  }
  while (to < text.length && !/\s/.test(text[to])) {
    ++to;
  }
  return {
    start: { run: place.run, offset: from, paragraph: place.paragraph },
    end: { run: place.run, offset: to, paragraph: place.paragraph },
  };
}

export class Marks extends Part<TextEditor> {
  // Where `state.pending` was set: it is dropped when the caret moves away.
  private pendingAt: Place | null = null;

  /// What @p runs agree on: a key per property with one value across them,
  /// and none where they differ.
  summaryOf(runs: HTMLElement[]) {
    const result: Partial<ShownTextStyle> = {};
    if (runs.length === 0) {
      return result;
    }
    const styles: ShownTextStyle[] = [];
    for (let i = 0; i < runs.length; ++i) {
      styles.push(this.owner.styles.styleOf(runs[i]));
    }
    for (let p = 0; p < properties.length; ++p) {
      const key = properties[p];
      let agreed = true;
      for (let j = 1; j < styles.length && agreed; ++j) {
        agreed = styles[j][key] === styles[0][key];
      }
      if (agreed) {
        copyKey(result, styles[0], key);
      }
    }
    return result;
  }

  /// Every run of the view in document order.
  private allRuns() {
    return Array.from(
      this.owner.model
        .modelRoot()
        .querySelectorAll<HTMLElement>("x-s[data-odr-id]"),
    );
  }

  private runsBetween(from: HTMLElement, to: HTMLElement) {
    const all = this.allRuns();
    const note = from.closest("x-annotation");
    return all
      .slice(all.indexOf(from), all.indexOf(to) + 1)
      .filter((run) => run.closest("x-annotation") === note);
  }

  /// States @p style on what @p at covers, cutting a run covered in part so
  /// the mark lands on the covered text alone. Answers the range marked, or
  /// null where it cannot be named.
  markRange(at: Span, style: TextStyle): Span | null {
    const start = this.runFrom(at.start, 1);
    const end = this.runFrom(at.end, -1);
    if (start === null || end === null) {
      return null;
    }
    if (start.run !== end.run && !coversOnlyText(start, end)) {
      return null;
    }
    if (
      start.paragraph !== end.paragraph &&
      paragraphsBetween(start.paragraph, end.paragraph) === null
    ) {
      return null;
    }

    // an end that covers none of its run steps over to the next one
    const all = this.runsBetween(start.run, end.run);
    let from = 0;
    let to = all.length - 1;
    if (to < 0) {
      return null;
    }
    let first = start.run;
    let last = end.run;
    let startOffset = start.offset;
    let endOffset = end.offset;
    if (startOffset >= first.textContent.length && from < to) {
      first = all[++from];
      startOffset = 0;
    }
    if (endOffset === 0 && to > from) {
      last = all[--to];
      endOffset = last.textContent.length;
    }
    if (from > to || (first === last && startOffset >= endOffset)) {
      return null;
    }

    if (startOffset > 0) {
      const whole = first.textContent;
      this.owner.history.perform(
        this.owner.steps.setRunText(first, whole.slice(0, startOffset)),
      );
      const head = first;
      first = this.owner.history.perform(
        this.owner.steps.insertRun(head, "after", whole.slice(startOffset)),
      ).run;
      if (last === head) {
        last = first;
        endOffset -= startOffset;
      }
    }
    if (endOffset < last.textContent.length) {
      const text = last.textContent;
      this.owner.history.perform(
        this.owner.steps.setRunText(last, text.slice(0, endOffset)),
      );
      this.owner.history.perform(
        this.owner.steps.insertRun(last, "after", text.slice(endOffset)),
      );
    }

    const runs = this.runsBetween(first, last);
    for (let i = 0; i < runs.length; ++i) {
      this.owner.history.perform(this.owner.styles.setRunStyle(runs[i], style));
    }
    return {
      start:
        at.start.run === null
          ? at.start
          : { run: first, offset: 0, paragraph: paragraphOf(first)! },
      end:
        at.end.run === null
          ? at.end
          : {
              run: last,
              offset: last.textContent.length,
              paragraph: paragraphOf(last)!,
            },
    };
  }

  /// @p place, or where it is a paragraph without a run the edge of the next
  /// run on the @p direction side; null where neither names text.
  private runFrom(place: Place, direction: number): RunPlace | null {
    if (place.run !== null) {
      return place;
    }
    if (runsOf(place.paragraph).length > 0) {
      return null;
    }
    const side =
      direction > 0
        ? Node.DOCUMENT_POSITION_FOLLOWING
        : Node.DOCUMENT_POSITION_PRECEDING;
    const beyond = this.allRuns().filter(
      (run) => (place.paragraph.compareDocumentPosition(run) & side) !== 0,
    );
    const run = direction > 0 ? beyond[0] : beyond.pop();
    return run === undefined
      ? null
      : {
          run,
          offset: direction > 0 ? 0 : run.textContent.length,
          paragraph: paragraphOf(run)!,
        };
  }

  /// The runs @p at reaches, for what a toggle or a host's buttons read.
  coveredRuns(at: Span | null) {
    if (at === null || isCollapsed(at)) {
      return at === null || at.start.run === null ? [] : [at.start.run];
    }
    const start = this.runFrom(at.start, 1);
    const end = this.runFrom(at.end, -1);
    return start === null || end === null
      ? []
      : this.runsBetween(start.run, end.run);
  }

  dropPending() {
    this.owner.state.pending = null;
    this.pendingAt = null;
  }

  /// Whether @p at is a collapsed caret still where a pending mark was set.
  pendingApplies(at: Span | null) {
    return (
      this.owner.state.pending !== null &&
      at !== null &&
      isCollapsed(at) &&
      samePlace(this.pendingAt, at.start)
    );
  }

  /// Has @p mark wait for the text typed next at @p at.
  setPending(mark: TextStyle, at: Place) {
    this.owner.state.pending = mark;
    this.pendingAt = at;
  }

  /// Marks @p typed, which `replaceRange` just put before @p caret, with the
  /// pending mark, and answers where the caret then sits.
  applyPending(caret: Place, typed: string): Place {
    const mark = this.owner.state.pending!;
    this.dropPending();
    const marked = this.markRange(
      {
        start: {
          run: caret.run,
          offset: caret.offset - typed.length,
          paragraph: caret.paragraph,
        },
        end: caret,
      },
      mark,
    );
    if (marked === null) {
      return caret;
    }
    return {
      run: marked.end.run!,
      offset: marked.end.run!.textContent.length,
      paragraph: marked.end.paragraph,
    };
  }
}
