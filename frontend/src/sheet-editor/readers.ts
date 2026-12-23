// The formula cells of a sheet as the log leaves them: where they are, what
// they read, and which an edit reaches.

import type { CellPosition } from "../../page-api";
import type { Op } from "../odr.ts";
import type { FormulaEntry } from "./compute.ts";
import { STRUCTURE_OPS } from "./ops.ts";
import {
  bound,
  movedIndex,
  movedSpan,
  positionsOf,
  readsAny,
} from "./ranges.ts";
import type { CellBox, FormulaPlace } from "./ranges.ts";

/// A formula cell and what it reads in this sheet.
export interface Reader<Cell = HTMLTableCellElement> extends FormulaPlace {
  cell: Cell;
  formula: string | null;
  /// The row and column ops `formula` has yet to be moved by.
  moves: Op[];
  reads: CellBox[];
}

/// A reader as the log leaves it; `marked` where its result may differ.
export interface MovedReader<Cell = HTMLTableCellElement>
  extends Reader<Cell>, FormulaEntry {}

/// The cell a `setCell` op of a formula wrote, and what the formula reads
/// there, so the log can replay it.
export interface WrittenFormula<Cell = HTMLTableCellElement> {
  cell: Cell;
  reads: string | null;
}

/// The boxes of `data-odr-reads` @p stated that lie in the sheet @p sheetId.
export function boxesOf(stated: string, sheetId: number) {
  const boxes: CellBox[] = [];
  const groups = stated === "" ? [] : stated.split(" ");
  for (let j = 0; j < groups.length; ++j) {
    const parts = groups[j].split(",");
    if (parts.length === 5 && Number(parts[0]) === sheetId) {
      boxes.push([
        bound(parts[1]),
        bound(parts[2]),
        bound(parts[3]),
        bound(parts[4]),
      ]);
    }
  }
  return boxes;
}

/// Moves formula positions and dependencies through @p ops, marking changed
/// inputs and omitting deleted cells.
export function movedReaders<Cell>(
  readers: Reader<Cell>[],
  ops: Op[],
  written: WeakMap<Op, WrittenFormula<Cell>>,
  sheetId: number,
) {
  let entries = readers.map((entry): MovedReader<Cell> => ({
    cell: entry.cell,
    formula: entry.formula,
    moves: entry.moves.slice(),
    array: entry.array,
    at: { column: entry.at.column, row: entry.at.row },
    reads: entry.reads.map((box) => box.slice() as CellBox),
    marked: false,
  }));
  ops.forEach((op) => {
    if (op.op === "setCell") {
      entries = entries.filter((entry) => {
        entry.marked =
          entry.marked || readsAny(entry, [op as Op & CellPosition]);
        return entry.at.column !== op.column || entry.at.row !== op.row;
      });
      // a formula written into the cell is new, so it computes too
      const typed = written.get(op);
      if (typed !== undefined) {
        entries.push({
          cell: typed.cell,
          formula: op.value.formula,
          moves: [],
          array: null,
          at: { column: op.column, row: op.row },
          reads: boxesOf(typed.reads || "", sheetId),
          marked: true,
        });
      }
      return;
    }
    const axis = STRUCTURE_OPS[op.op];
    if (axis === undefined) {
      return;
    }
    // a box is [first column, last column, first row, last row]
    const low = axis === "row" ? 2 : 0;
    entries = entries.filter((entry) => {
      // As in native recalculation: position-sensitive formulas can change
      // even when the values they read do not.
      entry.marked = true;
      entry.moves.push(op);
      if (op.otherSheet) {
        return true;
      }
      entry.at[axis] = movedIndex(op, entry.at[axis])!;
      entry.reads = entry.reads
        .map((box) => {
          const span = movedSpan(op, box[low], box[low + 1]);
          if (span === null) {
            return null;
          }
          const moved = box.slice() as CellBox;
          moved[low] = span[0];
          moved[low + 1] = span[1];
          return moved;
        })
        .filter((box) => box !== null);
      return entry.at[axis] !== null;
    });
  });
  return entries;
}

/// Marks every one of @p entries that reads a marked one, through others too.
export function markDependents(entries: FormulaEntry[]) {
  let frontier = entries.filter((entry) => entry.marked);
  while (frontier.length > 0) {
    const positions: CellPosition[] = [];
    frontier.forEach((entry) => {
      positions.push(...positionsOf(entry));
    });
    frontier = entries.filter(
      (entry) => !entry.marked && readsAny(entry, positions),
    );
    frontier.forEach((entry) => {
      entry.marked = true;
    });
  }
}
