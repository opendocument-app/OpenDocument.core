// The cells a formula reads and fills, and how they move with rows and
// columns.

import type { CellPosition } from "../../page-api";
import type {
  FormulaMatrix,
  FormulaResult,
  Op,
  RowRun,
  SheetExtent,
} from "../odr.ts";
import { STRUCTURE_OPS } from "./ops.ts";
import type { Axis } from "./ops.ts";

/// The first and last column, then the first and last row.
export type CellBox = [
  firstColumn: number,
  lastColumn: number,
  firstRow: number,
  lastRow: number,
];

/// A cell a formula is in, with the range its array formula fills.
export interface FormulaPlace {
  at: CellPosition;
  array: SheetExtent | null;
}

export function bound(text: string) {
  return text === "*" ? Infinity : Number(text);
}

/// The columns and rows an array formula fills from @p cell, null for a
/// cell that states none.
export function arrayOf(cell: Element): SheetExtent | null {
  const stated = cell.getAttribute("data-odr-array");
  if (stated === null) {
    return null;
  }
  const parts = stated.split(",");
  return { columns: Number(parts[0]), rows: Number(parts[1]) };
}

/// The positions @p entry fills: its own, and every other cell of its
/// array formula.
export function positionsOf(entry: FormulaPlace): CellPosition[] {
  if (entry.array === null) {
    return [entry.at];
  }
  const result: CellPosition[] = [];
  for (let row = 0; row < entry.array.rows; ++row) {
    for (let column = 0; column < entry.array.columns; ++column) {
      result.push({
        column: entry.at.column + column,
        row: entry.at.row + row,
      });
    }
  }
  return result;
}

/// What an array formula's @p result puts at (@p column, @p row) of its
/// range: a single row or column repeats, and past the result is `#N/A`.
export function spread(
  result: FormulaMatrix,
  column: number,
  row: number,
): FormulaResult {
  const c = result.columns === 1 ? 0 : column;
  const r = result.rows === 1 ? 0 : row;
  if (c >= result.columns || r >= result.rows) {
    return { type: "error", text: "#N/A" };
  }
  return result.cells[r * result.columns + c];
}

export function readsAny(
  entry: { reads: CellBox[] },
  positions: CellPosition[],
) {
  for (let i = 0; i < entry.reads.length; ++i) {
    const box = entry.reads[i];
    for (let j = 0; j < positions.length; ++j) {
      const at = positions[j];
      if (
        at.column >= box[0] &&
        at.column <= box[1] &&
        at.row >= box[2] &&
        at.row <= box[3]
      ) {
        return true;
      }
    }
  }
  return false;
}

/// Where a row or column @p index goes under a row or column op along its
/// axis, null where a delete takes it. An unbounded one stays unbounded.
export function movedIndex(op: Op, index: number): number | null {
  const edge = op[STRUCTURE_OPS[op.op]!];
  if (index < edge) {
    return index;
  }
  if (op.op.indexOf("insert") === 0) {
    return index + op.count;
  }
  return index < edge + op.count ? null : index - op.count;
}

/// What @p first to @p last span after the op, as the library moves a
/// range: null where a delete takes all of them.
export function movedSpan(
  op: Op,
  first: number,
  last: number,
): [first: number, last: number] | null {
  const edge = op[STRUCTURE_OPS[op.op]!];
  const inserts = op.op.indexOf("insert") === 0;
  if (!inserts && first >= edge && last < edge + op.count) {
    return null;
  }
  const from = movedIndex(op, first);
  const to = movedIndex(op, last);
  return [from === null ? edge : from, to === null ? edge - 1 : to];
}

/// Whether @p count rows or columns at @p index cut through the range of the
/// array formula of @p entry, which the library refuses as it refuses a cut
/// merge.
export function cutsArray(
  entry: FormulaPlace,
  axis: Axis,
  index: number,
  count: number,
  insert: boolean,
) {
  if (entry.array === null) {
    return false;
  }
  const first = entry.at[axis];
  const last =
    first + (axis === "row" ? entry.array.rows : entry.array.columns) - 1;
  if (insert) {
    return first < index && index <= last;
  }
  const end = index + count - 1;
  return !(end < first || index > last || (index <= first && end >= last));
}

/// Where @p ops move the position @p at of the sheet @p sheet, null where it
/// goes.
export function movedPosition(
  ops: Op[],
  sheet: number,
  at: CellPosition,
): CellPosition | null {
  const to: Record<Axis, number | null> = { column: at.column, row: at.row };
  ops.forEach((op) => {
    const axis = STRUCTURE_OPS[op.op];
    if (axis !== undefined && op.sheet === sheet && to[axis] !== null) {
      to[axis] = movedIndex(op, to[axis]!);
    }
  });
  return to.column === null || to.row === null ? null : (to as CellPosition);
}

/// @p rows as runs of neighbours, the last one first, so that deleting one
/// moves none of the others.
export function runsOf(rows: number[]) {
  const runs: RowRun[] = [];
  rows
    .slice()
    .sort((one, other) => other - one)
    .forEach((row) => {
      const run = runs[runs.length - 1];
      if (run !== undefined && run.index === row + 1) {
        run.index = row;
        run.count += 1;
      } else {
        runs.push({ index: row, count: 1 });
      }
    });
  return runs;
}
