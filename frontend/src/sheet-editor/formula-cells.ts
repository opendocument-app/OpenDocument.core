// The formula cells of a sheet as the log leaves them: where they are, what
// they read, and which an edit reaches.

import type { CellPosition } from "../../page-api";
import type { Op } from "../odr.ts";
import { STRUCTURE_OPS } from "./ops.ts";
import {
  bound,
  movedIndex,
  movedSpan,
  positionsOf,
  readsAny,
} from "./ranges.ts";
import type { CellBox, FormulaPlace } from "./ranges.ts";

/// What a formula reads in another sheet.
export interface ElsewhereBox {
  sheet: number;
  box: CellBox;
}

/// A formula cell, what it reads in its own sheet, and what in others.
export interface FormulaCell<Cell = HTMLTableCellElement> extends FormulaPlace {
  cell: Cell;
  formula: string | null;
  /// The row and column ops `formula` has yet to be moved by.
  moves: Op[];
  reads: CellBox[];
  elsewhere: ElsewhereBox[];
}

/// A formula cell as the log leaves it; `marked` where its result may differ.
export interface MovedFormulaCell<
  Cell = HTMLTableCellElement,
> extends FormulaCell<Cell> {
  marked: boolean;
}

/// The cell a `setCell` op of a formula wrote, and what the formula reads
/// there, so the log can replay it.
export interface WrittenFormula<Cell = HTMLTableCellElement> {
  cell: Cell;
  reads: string | null;
}

/// The boxes of `data-odr-reads` @p stated: `reads` in the sheet @p sheetId,
/// `elsewhere` in others.
export function boxesOf(stated: string, sheetId: number) {
  const reads: CellBox[] = [];
  const elsewhere: ElsewhereBox[] = [];
  const groups = stated === "" ? [] : stated.split(" ");
  for (const group of groups) {
    const parts = group.split(",");
    if (parts.length !== 5) {
      continue;
    }
    const box: CellBox = [
      bound(parts[1]),
      bound(parts[2]),
      bound(parts[3]),
      bound(parts[4]),
    ];
    const sheet = Number(parts[0]);
    if (sheet === sheetId) {
      reads.push(box);
    } else {
      elsewhere.push({ sheet, box });
    }
  }
  return { reads, elsewhere };
}

/// @p box after the row or column op @p op of its sheet, null where a delete
/// takes it.
function movedBox(op: Op, box: CellBox): CellBox | null {
  // a box is [first column, last column, first row, last row]
  const low = STRUCTURE_OPS[op.op] === "row" ? 2 : 0;
  const span = movedSpan(op, box[low], box[low + 1]);
  if (span === null) {
    return null;
  }
  const moved = box.slice() as CellBox;
  moved[low] = span[0];
  moved[low + 1] = span[1];
  return moved;
}

/// Moves formula positions and dependencies through @p ops, marking changed
/// inputs and omitting deleted cells.
export function movedFormulaCells<Cell>(
  cells: FormulaCell<Cell>[],
  ops: Op[],
  written: WeakMap<Op, WrittenFormula<Cell>>,
  sheetId: number,
) {
  let entries = cells.map((entry): MovedFormulaCell<Cell> => ({
    cell: entry.cell,
    formula: entry.formula,
    moves: entry.moves.slice(),
    array: entry.array,
    at: { column: entry.at.column, row: entry.at.row },
    reads: entry.reads.map((box) => box.slice() as CellBox),
    elsewhere: entry.elsewhere,
    marked: false,
  }));
  ops.forEach((op) => {
    if (op.op === "setCell") {
      entries = entries.filter((entry) => {
        entry.marked ||= readsAny(entry, [op as Op & CellPosition]);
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
          ...boxesOf(typed.reads || "", sheetId),
          marked: true,
        });
      }
      return;
    }
    const axis = STRUCTURE_OPS[op.op];
    if (axis === undefined) {
      return;
    }
    entries = entries.filter((entry) => {
      // As in native recalculation: position-sensitive formulas can change
      // even when the values they read do not.
      entry.marked = true;
      entry.moves.push(op);
      if (op.otherSheet) {
        const elsewhere: ElsewhereBox[] = [];
        entry.elsewhere.forEach((each) => {
          const box =
            each.sheet === op.sheetId ? movedBox(op, each.box) : each.box;
          if (box !== null) {
            elsewhere.push({ sheet: each.sheet, box });
          }
        });
        entry.elsewhere = elsewhere;
        return true;
      }
      entry.at[axis] = movedIndex(op, entry.at[axis])!;
      entry.reads = entry.reads
        .map((box) => movedBox(op, box))
        .filter((box) => box !== null);
      return entry.at[axis] !== null;
    });
  });
  return entries;
}

function allPositionsOf(entries: MovedFormulaCell<unknown>[]) {
  const positions: CellPosition[] = [];
  entries.forEach((entry) => {
    positions.push(...positionsOf(entry));
  });
  return positions;
}

/// A sheet as its log leaves it: the cells written, and its formulas.
export interface LinkedSheet<Cell = HTMLTableCellElement> {
  id: number;
  written: CellPosition[];
  entries: MovedFormulaCell<Cell>[];
}

/// Marks the formulas that a write reaches across @p sheets, on its own sheet
/// too.
export function markLinked(sheets: LinkedSheet<unknown>[]) {
  sheets.forEach((sheet) => {
    markDependents(sheet.entries);
  });
  const linking = sheets.map((sheet) =>
    sheet.entries.filter((entry) => entry.elsewhere.length > 0),
  );
  // what of each sheet has yet to be looked for in the others
  let changed = sheets.map((sheet) => [
    ...sheet.written,
    ...allPositionsOf(sheet.entries.filter((entry) => entry.marked)),
  ]);
  while (changed.some((positions) => positions.length > 0)) {
    const next: CellPosition[][] = sheets.map(() => []);
    sheets.forEach((sheet, at) => {
      const reached = linking[at].filter(
        (entry) =>
          !entry.marked &&
          sheets.some((from, i) =>
            readsAny(
              {
                reads: entry.elsewhere
                  .filter((each) => each.sheet === from.id)
                  .map((each) => each.box),
              },
              changed[i],
            ),
          ),
      );
      if (reached.length === 0) {
        return;
      }
      const before = new Set(sheet.entries.filter((entry) => entry.marked));
      reached.forEach((entry) => {
        entry.marked = true;
      });
      markDependents(sheet.entries);
      next[at] = allPositionsOf(
        sheet.entries.filter((entry) => entry.marked && !before.has(entry)),
      );
    });
    changed = next;
  }
}

/// Marks every one of @p entries that reads a marked one, through others too.
export function markDependents(entries: MovedFormulaCell<unknown>[]) {
  let frontier = entries.filter((entry) => entry.marked);
  while (frontier.length > 0) {
    const positions = allPositionsOf(frontier);
    frontier = entries.filter(
      (entry) => !entry.marked && readsAny(entry, positions),
    );
    frontier.forEach((entry) => {
      entry.marked = true;
    });
  }
}
