// The changes of a plain text and the ops they travel as, at offsets into the
// whole of it.

import type { Op, TextDifference } from "../odr.ts";

/// A place in the text by its line. `line` is -1 outside the text.
export interface LinePosition {
  line: number;
  offset: number;
}

export interface Change {
  type: "insertText" | "removeText";
  text: string;
  position: LinePosition;
  /// Whether it is one undo with the change before it.
  joined?: boolean;
}

export function invertChange(change: Change): Change {
  return {
    type: change.type === "insertText" ? "removeText" : "insertText",
    text: change.text,
    position: change.position,
  };
}

export function invertOp(op: Op): Op {
  return {
    op: op.op === "insertText" ? "deleteText" : "insertText",
    offset: op.offset,
    text: op.text,
  };
}

/// Where a caret at @p caret goes as @p op applies.
export function shiftedBy(op: Op, caret: number | null): number | null {
  if (caret === null || op.offset >= caret) {
    return caret;
  }
  return op.op === "insertText"
    ? caret + op.text.length
    : Math.max(op.offset, caret - op.text.length);
}

/// @p offset into a text without the change @p written, where it is one into
/// the text with it: what is being composed is in no transaction yet.
export function offsetBefore(offset: number, written: TextDifference) {
  if (offset < written.offset + written.inserted.length) {
    return Math.min(offset, written.offset);
  }
  return offset - written.inserted.length + written.deleted.length;
}
