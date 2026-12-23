// The log a save reads and undo takes back, and the edits of the other
// participants.

import { odr } from "../odr.ts";
import type { Op, Stroke } from "../odr.ts";
import type { ElementId } from "../../page-api";
import {
  withView,
  logChanged,
  paragraphOf,
  refreshLineBox,
  paragraphAfter,
  addressed,
} from "./model.ts";
import { setParagraphList, setListLabel, setListStart } from "./lists.ts";
import {
  merges,
  continuations,
  removed,
  byId,
  texts,
  setRunText,
  insertRun,
  appendRun,
  insertLineBreak,
  insertImage,
  insertAnnotation,
  placeImage,
  insertStroke,
  removeElement,
  leaving,
  putReturning,
  splitParagraph,
  unmergeParagraph,
  mergeParagraph,
  setRunStyle,
  setParagraphStyle,
  insertParagraph,
  setFrameBox,
  slideInsertion,
  slideRemoval,
  slideMove,
  textBoxInsertion,
} from "./steps.ts";
import type { Box, Note, Picture, Step } from "./steps.ts";
import { insertTableBefore, remoteTableStep } from "./tables.ts";
import { dropPending, markFrames } from "./format.ts";
import { state } from "./state.ts";

// -------------------------------------------------------------------- log

// a step holds the operations it puts on the wire and the two halves of
// taking it back; `done` is what a save reads, `undone` what redo replays
export const done: Step[] = [];
export const undone: Step[] = [];

// undo and redo take all steps of one gesture together

export function perform<T extends Step | null>(step: T): T {
  if (step === null) {
    return step;
  }
  step.apply();
  return record(step);
}

/// Puts @p step on the log without applying it: the page shows it already.
/// A connected page sends its ops at once.
export function record<T extends Step>(step: T): T {
  step.gesture = state.gesture;
  done.push(step);
  undone.length = 0;
  sent.remember(odr.editing.submit(step.ops), step.ops, () => {
    step.revert();
    done.splice(done.lastIndexOf(step), 1);
  });
  logChanged();
  return step;
}

/// The ids of what @p step put in, as the session may restore those; none
/// without a session.
function madeBy(step: Step): ElementId[] {
  return !odr.editing.isConnected()
    ? []
    : step.ops
        .map(invertOp)
        .filter(
          (op): op is Op =>
            op !== null && /^remove(Element|Slide)$/.test(op.op),
        )
        .map((op) => (op.op === "removeSlide" ? op.page : op.id));
}

export function takeBack(step: Step) {
  const made = madeBy(step).map((id) => {
    const element =
      addressed(id) ||
      document.querySelector<HTMLElement>(`[data-odr-page="${id}"]`);
    if (element !== null) {
      leaving(element);
    }
    return { id, element };
  });
  step.revert();
  made.forEach((each) => {
    if (each.element !== null && each.element.parentNode === null) {
      removed.set(String(each.id), each.element);
    }
  });
}

export function applyAgain(step: Step) {
  step.apply();
  madeBy(step).forEach((id) => {
    removed.delete(String(id));
  });
}

// ------------------------------------------------------------- streaming

export const sent = odr.editing.sentLog(invertOp, applyRemote);

/// The op that takes @p op back, null for one that has none. See
/// `docs/design/editing.md`.
function invertOp(op: Op): Op | null {
  switch (op.op) {
    case "setText":
      return { op: "setText", id: op.id, from: op.text, text: op.from };
    case "insertText":
      return {
        op: "deleteText",
        id: op.id,
        offset: op.offset,
        text: op.text,
      };
    case "deleteText":
      return {
        op: "insertText",
        id: op.id,
        offset: op.offset,
        text: op.text,
      };
    case "insertRun":
    case "insertLineBreak":
    case "insertImage":
    case "insertStroke":
    case "insertAnnotation":
    case "insertTable":
    case "insertParagraph":
    case "insertTextBox":
    case "restoreElement":
      return { op: "removeElement", id: op.id };
    case "removeElement":
      return { op: "restoreElement", id: op.id };
    case "insertSlide":
      return { op: "removeSlide", page: op.id };
    case "removeSlide":
      return { op: "restoreElement", id: op.page };
    case "moveSlide":
      return {
        op: "moveSlide",
        page: op.page,
        from: op.index,
        index: op.from,
      };
    case "splitParagraph": {
      const merge: Op = {
        op: "mergeParagraph",
        paragraph: op.paragraph,
        next: op.id,
      };
      merges.set(merge, op.after === undefined ? null : op.after);
      return merge;
    }
    case "mergeParagraph": {
      const split: Op = {
        op: "splitParagraph",
        paragraph: op.paragraph,
        id: op.next,
      };
      const after = merges.get(op);
      if (after !== undefined && after !== null) {
        split.after = after;
      }
      return split;
    }
    case "setTextStyle":
    case "setParagraphStyle":
      return { op: op.op, id: op.id, from: op.style, style: op.from };
    case "setParagraphList":
      return { op: op.op, id: op.id, from: op.list, list: op.from };
    case "setListStart":
      if (continuations.has(op)) {
        return null;
      }
      return { op: op.op, id: op.id, from: op.start, start: op.from };
    case "setListLabel":
      return { op: op.op, id: op.id, from: op.label, label: op.from };
    case "setFrameBox":
      return { op: op.op, id: op.id, from: op.box, box: op.from };
    case "insertRows":
      return { op: "deleteRows", id: op.id, row: op.row, count: op.count };
    case "insertColumns":
      return {
        op: "deleteColumns",
        id: op.id,
        column: op.column,
        count: op.count,
      };
    default:
      return null;
  }
}

/// The step that applies another participant's @p op to this page. Throws
/// if the page lacks an element the op names.
function remoteStep(op: Op): Step | null {
  switch (op.op) {
    case "setText":
      return setRunText(checkedRun(op.id, 0, op.from, op.from), op.text);
    case "insertText":
    case "deleteText": {
      const at = op.offset;
      const run = checkedRun(
        op.id,
        at,
        op.op === "deleteText" ? op.text : "",
        null,
      );
      const text = run.textContent;
      return setRunText(
        run,
        op.op === "insertText"
          ? text.slice(0, at) + op.text + text.slice(at)
          : text.slice(0, at) + text.slice(at + op.text.length),
      );
    }
    case "insertRun":
      if (op.parent !== undefined) {
        return appendRun(byId(op.parent), op.text, op.id);
      }
      return op.after !== undefined
        ? insertRun(byId(op.after), "after", op.text, op.id)
        : insertRun(byId(op.before), "before", op.text, op.id);
    case "insertLineBreak":
      if (op.parent !== undefined) {
        return insertLineBreak(byId(op.parent), "parent", op.id);
      }
      return op.after !== undefined
        ? insertLineBreak(byId(op.after), "after", op.id)
        : insertLineBreak(byId(op.before), "before", op.id);
    case "insertTable":
      return insertTableBefore(
        byId(op.before),
        op.rows,
        op.columns,
        op.id,
        op.paragraphs,
      );
    case "insertRows":
    case "insertColumns":
    case "deleteRows":
    case "deleteColumns":
      return remoteTableStep(op);
    case "insertStroke":
      return insertStroke(
        op.page === undefined ? byId(op.paragraph) : pageById(op.page),
        op as Op & Stroke,
        op.id,
      );
    case "insertImage":
      if (op.page !== undefined) {
        return placeImage(pageById(op.page), op as Op & Picture, op.id);
      }
      if (op.parent !== undefined) {
        return insertImage(
          byId(op.parent),
          "parent",
          op as Op & Picture,
          op.id,
        );
      }
      return op.after !== undefined
        ? insertImage(byId(op.after), "after", op as Op & Picture, op.id)
        : insertImage(byId(op.before), "before", op as Op & Picture, op.id);
    case "insertAnnotation":
      if (op.parent !== undefined) {
        return insertAnnotation(
          byId(op.parent),
          "parent",
          op as Op & Note,
          op.id,
        );
      }
      return op.after !== undefined
        ? insertAnnotation(byId(op.after), "after", op as Op & Note, op.id)
        : insertAnnotation(byId(op.before), "before", op as Op & Note, op.id);
    case "removeElement":
      return removeElement(attached(byId(op.id)));
    case "restoreElement":
      return restoreStep(op.id);
    case "insertParagraph":
      return insertParagraph(byId(op.after), op.id);
    case "splitParagraph": {
      const paragraph = byId(op.paragraph);
      const after = op.after === undefined ? null : byId(op.after);
      const back = removed.get(String(op.id));
      return back === undefined
        ? splitParagraph(paragraph, after, op.id)
        : unmergeParagraph(paragraph, after, back);
    }
    case "mergeParagraph": {
      const merged = byId(op.paragraph);
      const next = byId(op.next);
      if (paragraphAfter(merged) !== next) {
        throw new Error(`element ${op.next} does not follow`);
      }
      return mergeParagraph(merged);
    }
    case "insertSlide":
      return slideInsertion(op.index, op.layout, op);
    case "removeSlide":
      return slideRemoval(attached(pageById(op.page)));
    case "moveSlide":
      return slideMove(attached(pageById(op.page)), op.index);
    case "insertTextBox":
      return textBoxInsertion(pageById(op.page), op as Op & Box, op);
    case "setTextStyle":
      return setRunStyle(byId(op.id), op.style);
    case "setParagraphStyle":
      return setParagraphStyle(byId(op.id), op.style);
    case "setFrameBox":
      return setFrameBox(byId(op.id), op.box);
    case "setParagraphList": {
      const listing = setParagraphList(byId(op.id), op.list);
      if (listing === null) {
        throw new Error(`paragraph ${op.id} cannot take that list`);
      }
      return listing;
    }
    case "setListStart": {
      const restart = setListStart(byId(op.id), op.start);
      if (restart === null) {
        throw new Error(`paragraph ${op.id} cannot restart`);
      }
      return restart;
    }
    case "setListLabel": {
      const relabel = setListLabel(byId(op.id), op.label);
      if (relabel === null) {
        throw new Error(`paragraph ${op.id} cannot take that label`);
      }
      return relabel;
    }
    default:
      throw new Error(`no view of ${op.op}`);
  }
}

/// The run @p id, checked to hold @p expected at @p offset, and to be
/// exactly @p whole unless that is null. A page that differs from the
/// session must not apply an edit made on text it does not show.
function checkedRun(
  id: ElementId,
  offset: number,
  expected: string,
  whole: string | null,
) {
  const run = byId(id);
  const text = run.textContent;
  if (
    (whole !== null && text !== whole) ||
    offset > text.length ||
    text.slice(offset, offset + expected.length) !== expected
  ) {
    throw new Error(`run ${id} does not hold what the op replaces`);
  }
  return run;
}

/// The slide or drawing page of id @p id.
function pageById(id: ElementId) {
  const page =
    document.querySelector<HTMLElement>(`[data-odr-page="${id}"]`) ||
    removed.get(String(id));
  if (page === undefined || !page.hasAttribute("data-odr-page")) {
    throw new Error(`no page ${id}`);
  }
  return page;
}

function attached(element: HTMLElement) {
  if (element.parentNode === null) {
    throw new Error("the page took that element away already");
  }
  return element;
}

/// Puts back what the page took away, the element @p id names or one that
/// holds it.
function restoreStep(id: ElementId): Step {
  let key = String(id);
  let found = removed.get(key);
  if (found === undefined) {
    removed.forEach((candidate, candidateKey) => {
      if (
        found === undefined &&
        candidate.querySelector(`[data-odr-id="${key}"]`) !== null
      ) {
        found = candidate;
        key = candidateKey;
      }
    });
  }
  if (found === undefined) {
    throw new Error(`no removed element ${id}`);
  }
  const element = found;
  const styled = element.odrRemovedFrom!.styled;
  let paragraph: HTMLElement | null = null;
  return {
    ops: [],
    apply() {
      putReturning(element);
      paragraph = element.nodeName === "X-P" ? null : paragraphOf(element);
      if (styled !== null) {
        element.parentNode!.insertBefore(styled, element.nextSibling);
      }
      if (paragraph !== null) {
        refreshLineBox(paragraph);
      }
      removed.delete(key);
    },
    revert() {
      element.parentNode!.removeChild(element);
      if (styled !== null) {
        styled.parentNode!.removeChild(styled);
      }
      if (paragraph !== null) {
        refreshLineBox(paragraph);
      }
      removed.set(key, element);
    },
  };
}

/// Applies another participant's transaction to the page, whole or not at
/// all. The page's own undo history ends there.
export function applyRemote(ops: Op[]): boolean {
  dropPending();
  // its offset may not hold any more
  state.composedMark = null;
  return withView(() => {
    const applied: Step[] = [];
    try {
      for (let i = 0; i < ops.length; ++i) {
        const step = remoteStep(ops[i]);
        if (step !== null) {
          step.apply();
          applied.push(step);
        }
      }
    } catch (error) {
      for (let j = applied.length - 1; j >= 0; --j) {
        applied[j].revert();
      }
      return false;
    }
    done.length = 0;
    undone.length = 0;
    markFrames();
    return true;
  });
}

/// The ops that take @p steps back, last first; null where one has none.
export function inverseOf(steps: Step[]): Op[] | null {
  const ops: Op[] = [];
  for (let i = steps.length - 1; i >= 0; --i) {
    for (let j = steps[i].ops.length - 1; j >= 0; --j) {
      const inverse = invertOp(steps[i].ops[j]);
      if (inverse === null) {
        return null;
      }
      ops.push(inverse);
    }
  }
  return ops;
}

/// The ops that do @p steps again after their inverse, which brings back
/// what they created rather than creating it twice; null where one cannot,
/// as rows a delete took for good.
export function redoOf(steps: Step[]): Op[] | null {
  const ops: Op[] = [];
  for (let i = 0; i < steps.length; ++i) {
    for (let j = 0; j < steps[i].ops.length; ++j) {
      const inverse = invertOp(steps[i].ops[j]);
      const again = inverse === null ? null : invertOp(inverse);
      if (again === null) {
        return null;
      }
      ops.push(again);
    }
  }
  return ops;
}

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
function coalesce(ops: Op[]) {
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

export function operations() {
  const ops: Op[] = [];
  for (let i = 0; i < done.length; ++i) {
    for (let j = 0; j < done[i].ops.length; ++j) {
      ops.push(done[i].ops[j]);
    }
  }
  return coalesce(ops);
}
