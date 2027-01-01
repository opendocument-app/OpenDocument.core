// The style of the runs a range covers, and the mark that waits at the caret
// for the next typed text.

import {
  coversOnlyText,
  endOf,
  isCollapsed,
  lookAt,
  paragraphsBetween,
  samePlace,
  startOf,
} from "./caret.ts";
import { runsOf } from "./model.ts";
import type { Place, RunPlace, Span } from "./model.ts";
import { copyKey, properties } from "./styles.ts";
import type { ShownTextStyle, TextStyle } from "./styles.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

/// A collapsed range grown to the word the caret sits in, as Word does;
/// null at a word boundary. A range that is not collapsed is itself.
export function wordAround(at: Span): Span | null {
  if (!isCollapsed(at)) {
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

export class Marks extends Part<DocumentEditor> {
  /// A mark a toggle set on a collapsed caret, waiting for the next typed
  /// text, or null.
  pending: TextStyle | null = null;
  // where it was set: it is dropped when the caret moves away
  private pendingAt: Place | null = null;

  /// What @p runs agree on: a key per property with one value across them,
  /// and none where they differ.
  summaryOf(runs: HTMLElement[]) {
    const result: Partial<ShownTextStyle> = {};
    if (runs.length === 0) {
      return result;
    }
    const styles: ShownTextStyle[] = [];
    for (const run of runs) {
      styles.push(this.owner.styles.styleOf(run));
    }
    for (const key of properties) {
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
        this.owner.runSteps.setRunText(first, whole.slice(0, startOffset)),
      );
      const head = first;
      first = this.owner.history.perform(
        this.owner.runSteps.insertRun(head, "after", whole.slice(startOffset)),
      ).element;
      if (last === head) {
        last = first;
        endOffset -= startOffset;
      }
    }
    if (endOffset < last.textContent.length) {
      const text = last.textContent;
      this.owner.history.perform(
        this.owner.runSteps.setRunText(last, text.slice(0, endOffset)),
      );
      this.owner.history.perform(
        this.owner.runSteps.insertRun(last, "after", text.slice(endOffset)),
      );
    }

    for (const run of this.runsBetween(first, last)) {
      this.owner.history.perform(this.owner.styles.setRunStyle(run, style));
    }
    return {
      start: at.start.run === null ? at.start : startOf(first),
      end: at.end.run === null ? at.end : endOf(last),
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
    if (run === undefined) {
      return null;
    }
    return direction > 0 ? startOf(run) : endOf(run);
  }

  /// The runs @p at reaches, for what a toggle or a host's buttons read.
  coveredRuns(at: Span | null) {
    if (at === null) {
      return [];
    }
    if (isCollapsed(at)) {
      const look = lookAt(at.start);
      return look === null ? [] : [look];
    }
    const start = this.runFrom(at.start, 1);
    const end = this.runFrom(at.end, -1);
    return start === null || end === null
      ? []
      : this.runsBetween(start.run, end.run);
  }

  dropPending() {
    this.pending = null;
    this.pendingAt = null;
  }

  /// Whether @p at is a collapsed caret still where a pending mark was set.
  pendingApplies(at: Span | null) {
    return (
      this.pending !== null &&
      at !== null &&
      isCollapsed(at) &&
      samePlace(this.pendingAt, at.start) &&
      this.pendingAt!.after === at.start.after
    );
  }

  /// Has @p mark wait for the text typed next at @p at.
  setPending(mark: TextStyle, at: Place) {
    this.pending = mark;
    this.pendingAt = at;
  }

  /// Marks @p typed, which `replaceRange` just put before @p caret, with the
  /// pending mark, and answers where the caret then sits.
  applyPending(caret: Place, typed: string): Place {
    const mark = this.pending!;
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
    return marked === null ? caret : marked.end;
  }
}
