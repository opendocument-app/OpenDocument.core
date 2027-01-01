// What a delete key takes where the browser does not state it.

import {
  besideOf,
  boundaryBetween,
  endOf,
  endOfText,
  holdsField,
  isCollapsed,
  paragraphBoundary,
  removableWhole,
  runBeside,
  showsNothing,
  startOf,
  takingObject,
} from "./caret.ts";
import { addressedIn } from "./edits.ts";
import {
  breaksOf,
  paragraphBeside,
  paragraphOf,
  trailingBreakOf,
} from "./model.ts";
import type { RunPlace, Span } from "./model.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

// A delete whose range the browser did not state is one character, in the
// direction the key names. The word and line deletes are not on this list:
// guessing where a word ends would take away text the reader did not name.
export const extending: Record<string, number> = {
  deleteContentBackward: -1,
  deleteContentForward: 1,
};

/// The line break or picture between @p run and the run beside it on the
/// @p direction side, nearest to @p run; null where there is none.
function objectBeside(run: HTMLElement, direction: number) {
  const gap = besideOf(run, direction);
  const paragraph = paragraphOf(run)!;
  const breaks = breaksOf(paragraph);
  // one at the paragraph's edge moves along as the boundary goes
  const beside = runBeside(run, direction);
  const inside = beside?.paragraph === paragraph;
  const objects = addressedIn(paragraph).filter(
    (element) =>
      gap.intersectsNode(element) &&
      (breaks.includes(element) ||
        (inside &&
          removableWhole(element) &&
          element.querySelector("img") !== null)),
  );
  // the frame around a picture comes ahead of what it holds
  const nearest = objects[direction < 0 ? objects.length - 1 : 0];
  return nearest === undefined
    ? null
    : objects.find((object) => object.contains(nearest))!;
}

export class Deleting extends Part<DocumentEditor> {
  /// Grows a collapsed range by the one character a delete key takes, or by
  /// the line break or paragraph boundary it stands at - which takes no
  /// character. Null where there is nothing to take.
  extendForDelete(at: Span, direction: number): Span | null {
    if (at.object !== undefined || !isCollapsed(at)) {
      return at;
    }
    const place = at.start;
    const back = direction < 0;
    if (place.run === null) {
      // past a line break no run follows
      const trailing = back ? trailingBreakOf(place.paragraph) : null;
      if (trailing !== null) {
        return takingObject(endOfText(place.paragraph), trailing);
      }
      // Backspace past content no run carries, a picture, is not the key's
      if (back && !showsNothing(place.paragraph)) {
        return null;
      }
      const other = paragraphBeside(place.paragraph, direction, true);
      if (other === null) {
        return null;
      }
      return back
        ? boundaryBetween(other, place.paragraph)
        : boundaryBetween(place.paragraph, other);
    }
    let from: RunPlace = place;
    if (
      back ? place.offset <= 0 : place.offset >= place.run.textContent.length
    ) {
      const object = objectBeside(place.run, direction);
      if (object !== null) {
        return takingObject(place, object);
      }
      // a field takes no character, and the one beyond it is not the key's
      if (holdsField(besideOf(place.run, direction))) {
        return null;
      }
      const next = runBeside(place.run, direction);
      if (next === null) {
        return null;
      }
      // at the edge of a paragraph the boundary itself is what goes, so the
      // range takes no character with it
      if (next.paragraph !== place.paragraph) {
        if (!back) {
          return paragraphBoundary(place, next);
        }
        return next.paragraph.hidden ? null : paragraphBoundary(next, place);
      }
      from = back ? endOf(next.run) : startOf(next.run);
    }
    const reached = {
      ...from,
      offset: this.parts.editing.characterOffset(
        from.run.textContent,
        from.offset,
        direction,
      ),
    };
    return back
      ? { start: reached, end: place }
      : { start: place, end: reached };
  }
}
