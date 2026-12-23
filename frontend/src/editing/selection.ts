// A selection as it travels, moved past the edits of others.

import type { Op, Point } from "../odr.ts";
import type {
  CellPosition,
  EditSelection,
  ElementId,
  SelectionRange,
} from "../../page-api";

/// A cell as `transformPosition` takes it.
interface SheetCell extends CellPosition {
  sheet: number;
}

/// Where in a text; a plain file's names no element.
interface TextPlace {
  element?: ElementId;
  offset: number;
}

/// `position` moved past `ops`, null where they took what it names.
export type MovePosition = <P extends TextPlace | SheetCell>(
  position: P,
  ops: Op[],
  movesWithInsert: boolean,
) => P | null;

/// An `EditSelection` of any kind.
interface AnySelection {
  frame?: ElementId;
  slide?: ElementId;
  sheet?: number;
  ranges?: SelectionRange<TextPlace | CellPosition>[];
  editing?: boolean;
}

/// @p selection moved past @p ops by @p movePosition; null where an op took
/// what it names, or where the page has no transform and @p ops are not empty.
/// @p precedes tells whether the first of two points comes first.
export function moved(
  selection: AnySelection | null,
  ops: Op[],
  movePosition: MovePosition | null,
  precedes: (points: [Point, Point]) => boolean,
): EditSelection | null {
  if (selection === null || ops.length === 0) {
    return selection as EditSelection | null;
  }
  if (movePosition === null) {
    return null;
  }
  // a frame and a slide stay until an op takes them
  const holders = [selection.frame, selection.slide].filter(
    (id): id is ElementId => id !== undefined,
  );
  for (let h = 0; h < holders.length; ++h) {
    if (movePosition({ element: holders[h], offset: 0 }, ops, false) === null) {
      return null;
    }
  }
  if (selection.ranges === undefined) {
    return selection as EditSelection;
  }
  let sheet = selection.sheet;
  const ranges: SelectionRange<TextPlace | CellPosition>[] = [];
  for (let i = 0; i < selection.ranges.length; ++i) {
    if (sheet !== undefined) {
      const range = selection.ranges[i] as SelectionRange<CellPosition>;
      // a cell moves with its rows, columns and sheet
      const from = movePosition(
        Object.assign({ sheet: selection.sheet! }, range.anchor),
        ops,
        false,
      );
      const to = movePosition(
        Object.assign({ sheet: selection.sheet! }, range.focus),
        ops,
        false,
      );
      if (from === null || to === null) {
        return null;
      }
      sheet = from.sheet;
      ranges.push({
        anchor: { column: from.column, row: from.row },
        focus: { column: to.column, row: to.row },
      });
      continue;
    }
    const range = selection.ranges[i] as SelectionRange<TextPlace>;
    const collapsed =
      JSON.stringify(range.anchor) === JSON.stringify(range.focus);
    // an edge does not grow: text typed at the start lands before it
    const anchorFirst =
      range.anchor.element === range.focus.element
        ? range.anchor.offset <= range.focus.offset
        : precedes([range.anchor as Point, range.focus as Point]);
    const anchor = movePosition(range.anchor, ops, !collapsed && anchorFirst);
    const focus = movePosition(range.focus, ops, !collapsed && !anchorFirst);
    if (anchor === null || focus === null) {
      return null;
    }
    ranges.push({ anchor, focus });
  }
  const result: AnySelection = Object.assign({}, selection, { ranges });
  if (sheet !== undefined) {
    result.sheet = sheet;
  }
  return result as EditSelection;
}

/// Where @p ops leave their author's caret, null where they say nothing of
/// it.
export function caretAfter(ops: Op[]): EditSelection | null {
  const op = ops[ops.length - 1];
  let offset: number;
  switch (op.op) {
    case "insertText":
      offset = op.offset + op.text.length;
      break;
    case "deleteText":
      offset = op.offset;
      break;
    case "insertRun":
      offset = op.text.length;
      break;
    case "splitParagraph":
    case "insertParagraph":
      offset = 0;
      break;
    default:
      return null;
  }
  // a plain file's ops name no element
  const at: TextPlace =
    op.id === undefined ? { offset } : { element: op.id, offset };
  return { ranges: [{ anchor: at, focus: at }] };
}
