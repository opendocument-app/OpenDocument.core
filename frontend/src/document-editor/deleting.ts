// What a delete key takes where the browser does not state it.

import {
  besideOf,
  paragraphBoundary,
  boundaryBetween,
  holdsField,
  isCollapsed,
  removableWhole,
  runAfter,
  showsNothing,
  takingObject,
} from "./caret.ts";
import type { Place, RunEdge, Span } from "./caret.ts";
import { addressedIn } from "./edits.ts";
import {
  breaksOf,
  paragraphAfter,
  paragraphBefore,
  paragraphOf,
  runsOf,
  trailingBreakOf,
} from "./model.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

// A delete whose range the browser did not state is one character, in the
// direction the key names. The word and line deletes are not on this list:
// guessing where a word ends would take away text the reader did not name.
export const extending: Record<string, number> = {
  deleteContentBackward: -1,
  deleteContentForward: 1,
};

/// The run before @p run, reaching into the paragraph before where it is
/// the first - which is what Backspace at a paragraph start does.
function runBefore(run: HTMLElement): RunEdge | null {
  const paragraph = paragraphOf(run)!;
  const runs = runsOf(paragraph);
  const at = runs.indexOf(run);
  if (at > 0) {
    return { run: runs[at - 1], paragraph };
  }
  const previous = paragraphBefore(paragraph);
  if (previous === null) {
    return null;
  }
  const before = runsOf(previous);
  return before.length === 0
    ? null
    : { run: before[before.length - 1], paragraph: previous };
}

/// The line break or picture between @p run and the run beside it on the
/// @p direction side, nearest to @p run; null where there is none.
function objectBeside(run: HTMLElement, direction: number) {
  const gap = besideOf(run, direction);
  const paragraph = paragraphOf(run)!;
  const breaks = breaksOf(paragraph);
  // one at the paragraph's edge moves along as the boundary goes
  const beside = direction < 0 ? runBefore(run) : runAfter(run);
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
    if (place.run === null) {
      // past a line break no run follows
      const trailing = direction < 0 ? trailingBreakOf(place.paragraph) : null;
      if (trailing === null) {
        // Backspace past content no run carries, a picture, is not the key's
        if (direction < 0 && !showsNothing(place.paragraph)) {
          return null;
        }
        const other =
          direction < 0
            ? paragraphBefore(place.paragraph)
            : paragraphAfter(place.paragraph);
        if (other === null) {
          return null;
        }
        return direction < 0
          ? boundaryBetween(other, place.paragraph)
          : boundaryBetween(place.paragraph, other);
      }
      const last = runsOf(place.paragraph).pop();
      const end: Place =
        last === undefined
          ? place
          : {
              run: last,
              offset: last.textContent.length,
              paragraph: place.paragraph,
            };
      return takingObject(end, trailing);
    }
    const step = (run: Element, offset: number, by: number) =>
      this.parts.editing.characterOffset(run.textContent, offset, by);
    if (direction < 0) {
      if (place.offset > 0) {
        return {
          start: {
            run: place.run,
            offset: step(place.run, place.offset, -1),
            paragraph: place.paragraph,
          },
          end: place,
        };
      }
      const lineBefore = objectBeside(place.run, -1);
      if (lineBefore !== null) {
        return takingObject(place, lineBefore);
      }
      // a field takes no character, and the one beyond it is not the key's
      if (holdsField(besideOf(place.run, -1))) {
        return null;
      }
      const before = runBefore(place.run);
      if (before === null) {
        return null;
      }
      // at the start of a paragraph the boundary itself is what goes, so the
      // range takes no character with it
      if (before.paragraph !== place.paragraph) {
        return before.paragraph.hidden
          ? null
          : paragraphBoundary(before, place);
      }
      return {
        start: {
          run: before.run,
          offset: step(before.run, before.run.textContent.length, -1),
          paragraph: before.paragraph,
        },
        end: place,
      };
    }
    if (place.offset < place.run.textContent.length) {
      return {
        start: place,
        end: {
          run: place.run,
          offset: step(place.run, place.offset, 1),
          paragraph: place.paragraph,
        },
      };
    }
    const lineAfter = objectBeside(place.run, 1);
    if (lineAfter !== null) {
      return takingObject(place, lineAfter);
    }
    if (holdsField(besideOf(place.run, 1))) {
      return null;
    }
    const after = runAfter(place.run);
    if (after === null) {
      return null;
    }
    if (after.paragraph !== place.paragraph) {
      return paragraphBoundary(place, after);
    }
    return {
      start: place,
      end: {
        run: after.run,
        offset: step(after.run, 0, 1),
        paragraph: after.paragraph,
      },
    };
  }
}
