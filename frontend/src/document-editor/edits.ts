// What an edit does to the text: a range replaced, a paragraph split, an
// object put in at the caret.

import {
  besideOf,
  besideRuns,
  caretSpan,
  contentsOf,
  coversOnlyText,
  gapOf,
  holdsContent,
  holdsField,
  leadsOn,
  lookAt,
  paragraphsBetween,
  rangeBetween,
  removableWhole,
  runBeside,
  showsNothing,
  startOf,
} from "./caret.ts";
import {
  FIELD,
  isListBox,
  MARKER,
  paragraphAfter,
  paragraphOf,
  runsOf,
} from "./model.ts";
import type { Place, Span } from "./model.ts";
import { styledLineOf } from "./removed.ts";
import type { ElementStep, Where } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

/// Whether @p place can end a range that reaches to @p other.
function isEndOf(place: Place, other: Place) {
  return (
    place.run !== null ||
    (place.paragraph !== other.paragraph && showsNothing(place.paragraph))
  );
}

/// Whether @p start is the end of a paragraph and @p end the start of the
/// next, with nothing between them but fields, markers and line boxes.
function onlyBoundary(start: Place, end: Place) {
  if (
    start.run === null ||
    end.run === null ||
    start.paragraph === end.paragraph ||
    paragraphAfter(start.paragraph) !== end.paragraph ||
    end.offset !== 0 ||
    start.offset < start.run.textContent.length
  ) {
    return false;
  }
  const fragment = contentsOf(rangeBetween(start, end), `${FIELD},${MARKER}`);
  if (/\S/.test(fragment.textContent)) {
    return false;
  }
  return Array.from(fragment.querySelectorAll("[data-odr-id]")).every(
    (addressed) => addressed.tagName === "X-P",
  );
}

/// What @p paragraph holds that an operation can name, in document order:
/// its runs, and anything a range takes away whole.
export function addressedIn(paragraph: Element) {
  return Array.from(
    paragraph.querySelectorAll<HTMLElement>("[data-odr-id]"),
  ).filter(
    (element) =>
      (element.tagName === "X-S" || removableWhole(element)) &&
      paragraphOf(element) === paragraph,
  );
}

/// Whether a field sits right before @p place. A paragraph splits after a
/// run, so a split there would move the field.
export function followsField(place: Place) {
  return (
    place.run !== null &&
    place.offset === 0 &&
    holdsField(besideOf(place.run, -1))
  );
}

/// Whether a field sits right after @p place.
export function precedesField(place: Place) {
  return (
    place.offset === place.run?.textContent.length &&
    holdsField(besideOf(place.run, 1))
  );
}

export class Edits extends Part<DocumentEditor> {
  private get history() {
    return this.owner.history;
  }

  private get runSteps() {
    return this.owner.runSteps;
  }

  /// Puts what @p make makes at @p place, which is in no run. An operation
  /// inserts between two objects only by a split there.
  private putAt(place: Place, make: () => ElementStep): HTMLElement {
    const paragraph = place.paragraph;
    const split = leadsOn(place);
    if (split) {
      this.history.perform(
        this.owner.paragraphs.splitParagraph(paragraph, place.after!),
      );
    }
    const made = this.history.perform(make()).element;
    if (split) {
      this.history.perform(this.owner.paragraphs.mergeParagraph(paragraph));
    }
    return made;
  }

  /// Puts a run of @p text at @p place, which is in none.
  openRun(place: Place, text: string): HTMLElement {
    const look = lookAt(place);
    const run = this.putAt(place, () =>
      this.runSteps.appendRun(place.paragraph, text),
    );
    const style =
      look === null ? null : this.owner.styles.missingStyle(run, look);
    if (style !== null) {
      this.history.perform(this.owner.styles.setRunStyle(run, style));
    }
    return run;
  }

  /// Replaces what @p at covers with @p text, and answers where the caret
  /// then sits. One run, several runs, or several paragraphs - the last case
  /// merges what is left of the two ends into one paragraph.
  replaceRange(at: Span, text: string): Place | null {
    const start = at.start;
    const end = at.end;

    if (at.object !== undefined) {
      this.history.perform(this.owner.removed.removeElement(at.object));
      return text === "" ? start : this.replaceRange(caretSpan(start), text);
    }

    // the boundary alone goes, so what either paragraph holds moves with it
    if (at.boundary === true) {
      this.history.perform(
        this.owner.paragraphs.mergeParagraph(start.paragraph),
      );
      // an empty paragraph took the runs of the next, so the caret opens them
      const opened = runsOf(start.paragraph)[0];
      const joined: Place =
        start.run === null && opened !== undefined ? startOf(opened) : start;
      return text === "" ? joined : this.replaceRange(caretSpan(joined), text);
    }

    // Everything the range covers has to be expressible before any of it is
    // applied, or a refusal would leave half an edit on the page.
    const between =
      start.paragraph === end.paragraph
        ? []
        : paragraphsBetween(start.paragraph, end.paragraph);
    if (between === null) {
      return null;
    }
    if (start.run !== end.run || start.paragraph !== end.paragraph) {
      // an end has to be a run or an empty paragraph, and what lies between
      // has to be text
      if (!isEndOf(start, end) || !isEndOf(end, start)) {
        return null;
      }
      if (!coversOnlyText(start, end)) {
        return null;
      }
      // a field would stay while the text around it goes; the boundary alone
      // merges, and a field beside it moves with its paragraph
      if (
        holdsField(rangeBetween(start, end)) &&
        !(text === "" && onlyBoundary(start, end))
      ) {
        return null;
      }
    }

    if (start.paragraph !== end.paragraph) {
      return this.joinOver(start, end, between, text);
    }

    if (start.run === null) {
      if (text === "") {
        return start;
      }
      // no run ends there: the text opens one
      return {
        run: this.openRun(start, text),
        offset: text.length,
        paragraph: start.paragraph,
      };
    }

    const head = start.run.textContent.slice(0, start.offset);
    const caret: Place = {
      run: start.run,
      offset: head.length + text.length,
      paragraph: start.paragraph,
    };

    if (start.run === end.run) {
      this.history.perform(
        this.runSteps.setRunText(
          start.run,
          head + text + end.run.textContent.slice(end.offset),
        ),
      );
      return caret;
    }

    const tail = end.run!.textContent.slice(end.offset);
    this.history.perform(this.runSteps.setRunText(start.run, head + text));

    this.removeRunsBetween(start.paragraph, start.run, end.run);
    this.history.perform(this.runSteps.setRunText(end.run!, tail));
    return caret;
  }

  /// `replaceRange` over several paragraphs: what is left of each end joins,
  /// and what lies @p between goes whole.
  private joinOver(
    start: Place,
    end: Place,
    between: HTMLElement[],
    text: string,
  ): Place | null {
    if (start.run !== null) {
      const head = start.run.textContent.slice(0, start.offset);
      this.history.perform(this.runSteps.setRunText(start.run, head + text));
      this.removeRunsBetween(start.paragraph, start.run, null);
    }
    if (end.run !== null) {
      const tail = end.run.textContent.slice(end.offset);
      this.removeRunsBetween(end.paragraph, null, end.run);
      this.history.perform(this.runSteps.setRunText(end.run, tail));
    }

    // one in a list empties and merges, which takes its item along
    for (const paragraph of between) {
      if (isListBox(paragraph.parentElement)) {
        this.removeRunsBetween(paragraph, null, null);
        this.history.perform(
          this.owner.paragraphs.mergeParagraph(start.paragraph),
        );
      } else {
        this.history.perform(this.owner.removed.removeElement(paragraph));
      }
    }
    this.history.perform(this.owner.paragraphs.mergeParagraph(start.paragraph));

    if (start.run !== null) {
      return {
        run: start.run,
        offset: start.offset + text.length,
        paragraph: start.paragraph,
      };
    }
    // the empty paragraph took what was left of the end
    const caret = {
      run: end.run,
      offset: 0,
      paragraph: start.paragraph,
    } as Place;
    return text === "" ? caret : this.replaceRange(caretSpan(caret), text);
  }

  /// Removes what @p paragraph holds strictly between @p after and @p before;
  /// a null end means from the first, or to the last.
  private removeRunsBetween(
    paragraph: Element,
    after: HTMLElement | null,
    before: HTMLElement | null,
  ) {
    const held = addressedIn(paragraph);
    const from = after === null ? 0 : held.indexOf(after) + 1;
    const to = before === null ? held.length : held.indexOf(before);
    for (let i = from; i < to; ++i) {
      this.history.perform(this.owner.removed.removeElement(held[i]));
    }
  }

  /// Enter: what the caret covers goes, and the paragraph splits where it
  /// then sits. Answers where the caret lands, which is the head of the new
  /// paragraph.
  splitAt(at: Span): Place | null {
    // refused before anything changes
    if (followsField(at.start)) {
      return null;
    }
    const caret = this.replaceRange(at, "");
    if (caret === null) {
      return null;
    }
    const paragraph = caret.paragraph;

    if (leadsOn(caret)) {
      return this.splitAfter(paragraph, caret.after!);
    }
    if (caret.run === null) {
      const empty = this.history.perform(
        this.owner.paragraphs.insertParagraph(paragraph),
      );
      return besideRuns(empty.element);
    }

    let after: HTMLElement | null = caret.run;
    if (caret.offset >= caret.run.textContent.length) {
      // the caret is at the end of its run: nothing has to be cut
    } else if (caret.offset === 0) {
      const runs = runsOf(paragraph);
      const before = runs.indexOf(caret.run) - 1;
      after = before < 0 ? null : runs[before];
    } else {
      const whole = caret.run.textContent;
      this.history.perform(
        this.runSteps.setRunText(caret.run, whole.slice(0, caret.offset)),
      );
      this.history.perform(
        this.runSteps.insertRun(caret.run, "after", whole.slice(caret.offset)),
      );
    }

    return this.splitAfter(paragraph, after);
  }

  /// Splits @p paragraph after @p after, null for its start. Answers the head
  /// of the new paragraph.
  private splitAfter(paragraph: HTMLElement, after: HTMLElement | null): Place {
    const split = this.history.perform(
      this.owner.paragraphs.splitParagraph(paragraph, after),
    );
    const tail = split.tail!;
    const first = runsOf(tail)[0];
    if (first === undefined) {
      return besideRuns(tail);
    }
    return holdsContent(gapOf(tail, null, first))
      ? { run: null, offset: 0, paragraph: tail, after: null }
      : startOf(first);
  }

  /// What the caret covers goes, and what `make(anchor, where)` makes goes
  /// where it then sits, cutting the run there. Answers where the caret
  /// lands: past it, which `after` names where no run follows.
  insertAt(
    at: Span,
    make: (anchor: HTMLElement, where: Where) => ElementStep,
  ): Place | null {
    const caret = this.replaceRange(at, "");
    if (caret === null) {
      return null;
    }
    const run = caret.run;
    const paragraph = caret.paragraph;
    const past = (after: HTMLElement): Place => ({
      run: null,
      offset: 0,
      paragraph,
      after,
    });
    if (run === null) {
      return past(this.putAt(caret, () => make(paragraph, "parent")));
    }
    if (caret.offset === 0) {
      this.history.perform(make(run, "before"));
      return caret;
    }
    const text = run.textContent;
    if (caret.offset < text.length) {
      this.history.perform(
        this.runSteps.setRunText(run, text.slice(0, caret.offset)),
      );
      const tail = this.history.perform(
        this.runSteps.insertRun(run, "after", text.slice(caret.offset)),
      );
      this.history.perform(make(run, "after"));
      return startOf(tail.element);
    }
    const made = this.history.perform(make(run, "after"));
    const next = runBeside(run, 1);
    return next?.paragraph === paragraph &&
      !holdsContent(gapOf(paragraph, made.element, next.run))
      ? startOf(next.run)
      : past(made.element);
  }

  /// Shift+Enter: a line break at the caret.
  breakLineAt(at: Span) {
    return this.insertAt(at, this.runSteps.insertLineBreak);
  }

  /// Puts the caret where an edit left it: in a run, past a line break, or in
  /// a paragraph holding no run, which has nowhere but itself.
  restore(caret: Place) {
    if (caret.run !== null) {
      this.owner.caret.placeCaret(caret.run, caret.offset);
      return;
    }
    const range = document.createRange();
    if (caret.after) {
      range.setStartAfter(styledLineOf(caret.after) ?? caret.after);
    } else {
      range.setStart(caret.paragraph, 0);
    }
    range.collapse(true);
    this.owner.model.selectSource(range);
  }
}
