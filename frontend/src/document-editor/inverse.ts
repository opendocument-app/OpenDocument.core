// What takes an operation back.

import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import type { Step } from "./steps.ts";

// the run a merge's paragraph ended with, which its inverse splits after
export const merges = new WeakMap<Op, ElementId | null>();
// `setListStart`s that make a list continue another, whose style it takes
// and which it may join; as in the core, no op takes that back
export const continuations = new WeakSet<Op>();

/// The op that takes @p op back, null for one that has none. See
/// `docs/design/editing.md`.
export function invertOp(op: Op): Op | null {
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

/// The ops that take @p steps back, last first; null where one has none. List
/// changes side by side keep their order, which is down the document: an item
/// goes in below the one before it.
export function inverseOf(steps: Step[]): Op[] | null {
  const ops: Op[] = [];
  let listed: Op[] = [];
  const taken: Op[] = [];
  steps.forEach((step) => taken.push(...step.ops));
  for (const op of taken.reverse()) {
    const inverse = invertOp(op);
    if (inverse === null) {
      return null;
    }
    if (
      inverse.op !== "setParagraphList" ||
      listed.some((other) => other.id === inverse.id)
    ) {
      ops.push(...listed);
      listed = [];
    }
    if (inverse.op === "setParagraphList") {
      listed.unshift(inverse);
    } else {
      ops.push(inverse);
    }
  }
  return ops.concat(listed);
}

/// The ops that do @p steps again after their inverse, which brings back
/// what they created rather than creating it twice; null where one cannot,
/// as rows a delete took for good.
export function redoOf(steps: Step[]): Op[] | null {
  const ops: Op[] = [];
  for (const step of steps) {
    for (const op of step.ops) {
      const inverse = invertOp(op);
      const again = inverse === null ? null : invertOp(inverse);
      if (again === null) {
        return null;
      }
      ops.push(again);
    }
  }
  return ops;
}
