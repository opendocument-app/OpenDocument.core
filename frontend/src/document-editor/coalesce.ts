// What a save carries: the log with the edits to one element folded.

import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";

/// What the run of a text op held.
export interface TextChange {
  before: string;
  after: string;
}

// what a text op's run held before and after the step that made it, by op
export const texts = new WeakMap<Op, TextChange>();

/// A copy of @p op carrying @p text: folding must not write into the
/// operation its step hands over again after an undo and a redo.
function withText(op: Op, text: string) {
  const copy = {} as Op;
  for (const field in op) {
    if (Object.prototype.hasOwnProperty.call(op, field)) {
      copy[field] = op[field];
    }
  }
  copy.text = text;
  return copy;
}

// the fields an op names an element in
const NAMING = ["id", "after", "before", "parent", "paragraph", "page"];

/// The earlier operation of a kind in @p kinds on @p op's run. One of a
/// kind in @p skips on that run lies between them harmlessly - its text and
/// its style are independent - but any other operation naming the run
/// stops the walk: a run put beside it takes what it holds at that moment.
/// @p naming holds where in @p result an element is named, by its id.
function foldable(
  result: Op[],
  naming: Map<ElementId, number[]>,
  op: Op,
  kinds: string[],
  skips: string[],
) {
  const places = naming.get(op.id) || [];
  for (let i = places.length - 1; i >= 0; --i) {
    const earlier = result[places[i]];
    if (earlier.id === op.id && kinds.indexOf(earlier.op) !== -1) {
      return places[i];
    }
    if (earlier.id !== op.id || skips.indexOf(earlier.op) === -1) {
      return -1;
    }
  }
  return -1;
}

/// @p over's keys written over @p base's.
export function merged<T extends object>(base: T, over: Partial<T>): T {
  const result = {} as T;
  for (const key in base) {
    if (Object.prototype.hasOwnProperty.call(base, key)) {
      result[key] = base[key];
    }
  }
  for (const key in over) {
    if (Object.prototype.hasOwnProperty.call(over, key)) {
      result[key] = over[key] as T[typeof key];
    }
  }
  return result;
}

/// @p earlier with @p later's keys written over it: the first value each
/// key had, and the last it was given.
function withStyle(earlier: Op, later: Op): Op {
  return {
    op: earlier.op,
    id: earlier.id,
    from: merged(later.from, earlier.from),
    style: merged(earlier.style, later.style),
  };
}

const TEXT_OPS = ["setText", "insertText", "deleteText"];

/// The text @p op's run held before it, a fold of earlier ones included.
function textBefore(op: Op): string {
  return op.op === "setText" ? op.from : texts.get(op)!.before;
}

/// Folds what a save need not carry: several edits to one run are one
/// `setText` from the text it started at to the one it ends at, a run
/// created and typed into is one insert, and two marks on one run, or two
/// styles of one paragraph, are one where the later keys win. The result is
/// still invertible.
export function coalesce(ops: Op[]) {
  const result: Op[] = [];
  const naming = new Map<ElementId, number[]>();
  for (let i = 0; i < ops.length; ++i) {
    const op = ops[i];
    let at = -1;
    if (TEXT_OPS.indexOf(op.op) !== -1) {
      at = foldable(result, naming, op, ["insertRun"].concat(TEXT_OPS), [
        "setTextStyle",
      ]);
      if (at !== -1) {
        const after = texts.get(op)!.after;
        const earlier = result[at];
        result[at] =
          earlier.op === "insertRun"
            ? withText(earlier, after)
            : {
                op: "setText",
                id: op.id,
                from: textBefore(earlier),
                text: after,
              };
        continue;
      }
    }
    if (op.op === "setTextStyle") {
      at = foldable(result, naming, op, ["setTextStyle"], TEXT_OPS);
      if (at !== -1) {
        result[at] = withStyle(result[at], op);
        continue;
      }
    }
    if (op.op === "setParagraphStyle") {
      at = foldable(result, naming, op, ["setParagraphStyle"], []);
      if (at !== -1) {
        result[at] = withStyle(result[at], op);
        continue;
      }
    }
    NAMING.forEach((field) => {
      if (op[field] === undefined) {
        return;
      }
      const places = naming.get(op[field]) || [];
      if (places[places.length - 1] !== result.length) {
        places.push(result.length);
        naming.set(op[field], places);
      }
    });
    result.push(op);
  }
  return result;
}
