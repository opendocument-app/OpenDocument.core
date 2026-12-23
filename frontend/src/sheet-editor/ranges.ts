// The cells a formula reads: ranges, how they move with rows and columns, and
// the order to compute in.

import type { CellPosition } from "../../page-api";
import type { FormulaMatrix, FormulaResult, Op, SheetExtent } from "../odr.ts";

export type Axis = "row" | "column";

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

/// A formula cell and what it reads in this sheet.
export interface Reader extends FormulaPlace {
  cell: HTMLTableCellElement;
  formula: string | null;
  /// The row and column ops `formula` has yet to be moved by.
  moves: Op[];
  reads: CellBox[];
}

/// A reader as the log leaves it; `marked` where its result may differ.
export interface MovedReader extends Reader {
  marked: boolean;
}

export const STYLE_OPS = ["setCellStyle", "setRowStyle", "setColumnStyle"];
/// The axis a row or column op moves along.
export const STRUCTURE_OPS: Record<string, Axis | undefined> = {
  insertRows: "row",
  deleteRows: "row",
  insertColumns: "column",
  deleteColumns: "column",
};

/// Whether two style ops reach a cell in common. An absent axis is a whole
/// row or column.
export function overlaps(one: Op, other: Op) {
  return (
    (one.column === undefined ||
      other.column === undefined ||
      one.column === other.column) &&
    (one.row === undefined || other.row === undefined || one.row === other.row)
  );
}

/// The name of the sheet in @p other, as the file spells it.
export function statedName(other: Element) {
  return other.getAttribute("data-odr-sheet-name") || "";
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
  entry: Pick<Reader, "reads">,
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

/// The deepest a formula cell the page has no result for computes inside
/// another. Each level nests an evaluation in the wasm stack.
export const NESTING = 16;

/// For each of the @p marked entries, the ones it reads, itself too.
function readsOf(marked: MovedReader[]) {
  const byPosition = new Map<string, number>();
  marked.forEach((entry, i) => {
    positionsOf(entry).forEach((at) => {
      byPosition.set(`${at.column},${at.row}`, i);
    });
  });
  return marked.map((entry) => {
    const seen = new Set<number>();
    entry.reads.forEach((box) => {
      const area = (box[1] - box[0] + 1) * (box[3] - box[2] + 1);
      if (area <= marked.length) {
        for (let row = box[2]; row <= box[3]; ++row) {
          for (let column = box[0]; column <= box[1]; ++column) {
            const j = byPosition.get(`${column},${row}`);
            if (j !== undefined) {
              seen.add(j);
            }
          }
        }
        return;
      }
      marked.forEach((other, j) => {
        if (readsAny({ reads: [box] }, positionsOf(other))) {
          seen.add(j);
        }
      });
    });
    return seen;
  });
}

/// The @p marked entries, each after the marked ones it reads, so no
/// evaluation nests in another. The ones this cannot order come last: a
/// cycle, and a read of all of the sheet that looks like one.
export function inOrder(marked: MovedReader[]) {
  const dependents = marked.map((): number[] => []);
  const waits = marked.map(() => 0);
  readsOf(marked).forEach((seen, i) => {
    // a cell has no result while it computes, so reading itself gives
    // no answer, and a read of all its sheet still computes
    seen.forEach((j) => {
      if (j !== i) {
        dependents[j].push(i);
        ++waits[i];
      }
    });
  });
  const result: MovedReader[] = [];
  const ready: number[] = [];
  waits.forEach((count, i) => {
    if (count === 0) {
      ready.push(i);
    }
  });
  while (ready.length > 0) {
    const next = ready.pop()!;
    result.push(marked[next]);
    dependents[next].forEach((i) => {
      if (--waits[i] === 0) {
        ready.push(i);
      }
    });
  }
  marked.forEach((entry, i) => {
    if (waits[i] > 0) {
      result.push(entry);
    }
  });
  return result;
}

/// The groups of the @p marked entries that read each other, each after
/// the groups it reads (Kosaraju), as a recalculation iterates them.
export function cyclesOf(marked: MovedReader[]) {
  const reads = readsOf(marked);
  const readers = marked.map((): number[] => []);
  reads.forEach((seen, i) => {
    seen.forEach((j) => {
      readers[j].push(i);
    });
  });
  const finished: number[] = [];
  const seen = marked.map(() => false);
  marked.forEach((entry, start) => {
    if (seen[start]) {
      return;
    }
    seen[start] = true;
    const stack: [entry: number, rest: number[]][] = [
      [start, Array.from(reads[start])],
    ];
    while (stack.length > 0) {
      const top = stack[stack.length - 1];
      if (top[1].length > 0) {
        const j = top[1].pop()!;
        if (!seen[j]) {
          seen[j] = true;
          stack.push([j, Array.from(reads[j])]);
        }
      } else {
        finished.push(top[0]);
        stack.pop();
      }
    }
  });
  // over who reads each, latest finished first, gives the groups that
  // nothing reads first, so the list turns over at the end
  const placed = marked.map(() => false);
  const result: MovedReader[][] = [];
  finished.reverse().forEach((start) => {
    if (placed[start]) {
      return;
    }
    placed[start] = true;
    const group: number[] = [];
    const pending = [start];
    while (pending.length > 0) {
      const i = pending.pop()!;
      group.push(i);
      readers[i].forEach((j) => {
        if (!placed[j]) {
          placed[j] = true;
          pending.push(j);
        }
      });
    }
    if (group.length > 1 || reads[start].has(start)) {
      group.sort((a, b) => {
        const one = marked[a].at;
        const other = marked[b].at;
        return one.row - other.row || one.column - other.column;
      });
      result.push(group.map((i) => marked[i]));
    }
  });
  return result.reverse();
}

/// How far apart two steps of a cycle leave a cell: infinite where they
/// change what it is.
export function difference(before: FormulaResult, after: FormulaResult) {
  if (before.type === "number" && after.type === "number") {
    return Math.abs(after.number - before.number);
  }
  return JSON.stringify(before) === JSON.stringify(after) ? 0 : Infinity;
}
