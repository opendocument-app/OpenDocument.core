// The ops of a sheet: which move rows or columns, which style, the one that
// takes one back, and the log of them folded.

import type { Op } from "../odr.ts";

export type Axis = "row" | "column";

/// A sheet's table, as far as an op names it.
export type NamedSheet = Pick<Element, "getAttribute">;

/// A step of the log, on no one sheet where `table` is null.
export interface LoggedOps {
  table: NamedSheet | null;
  ops: Op[];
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
export function statedName(other: NamedSheet) {
  return other.getAttribute("data-odr-sheet-name") || "";
}

/// Whether @p op is about a drawn line, which no cell reads.
export function isStrokeOp(op: Op) {
  return /^insertStroke$|Element$/.test(op.op);
}

/// The op that takes @p op back, null for one that has none: a deleted row
/// or column, or a removed sheet.
export function inverseOf(op: Op): Op | null {
  const inverse: Op = Object.assign({}, op);
  switch (op.op) {
    case "setCell":
      inverse.from = op.value;
      inverse.value = op.from;
      return inverse;
    case "setCellStyle":
    case "setRowStyle":
    case "setColumnStyle":
      inverse.from = op.style;
      inverse.style = op.from;
      return inverse;
    case "insertRows":
      inverse.op = "deleteRows";
      return inverse;
    case "insertColumns":
      inverse.op = "deleteColumns";
      return inverse;
    case "insertSheet":
      return { op: "removeSheet", sheet: op.index };
    case "moveSheet":
      return { op: "moveSheet", sheet: op.index, index: op.sheet };
    case "insertStroke":
    case "restoreElement":
      return { op: "removeElement", id: op.id };
    case "removeElement":
      return { op: "restoreElement", id: op.id };
    default:
      return null;
  }
}

/// Coalesces values and style keys by position, with later writes winning.
/// Overlapping style operations and structural edits are merge barriers.
/// Where @p table is null, the wire operations. Otherwise the operations of
/// that sheet and the other sheets' reference moves, tagged with their stable
/// names. An op folded from one in @p written takes its entry.
export function coalesced<Written>(
  history: LoggedOps[],
  table: NamedSheet | null,
  written: WeakMap<Op, Written>,
) {
  const all = table === null;
  const result: Op[] = [];
  const byKey = new Map<string, number>();
  for (let i = 0; i < history.length; ++i) {
    const otherSheet = history[i].table !== table;
    const ops = history[i].ops;
    for (let j = 0; j < ops.length; ++j) {
      let op = ops[j];
      if (isStrokeOp(op)) {
        // no cell reads a drawing
        if (all) {
          result.push(op);
        }
        continue;
      }
      const structure = STRUCTURE_OPS[op.op] !== undefined;
      if (!all && otherSheet && !structure) {
        continue;
      }
      if (!all && structure) {
        op = Object.assign({}, op, {
          sheetName: statedName(history[i].table!),
          otherSheet,
        });
      }
      if (structure || /Sheet$/.test(op.op)) {
        byKey.clear();
        result.push(op);
        continue;
      }
      const key = `${op.op}:${op.sheet}:${op.column}:${op.row}`;
      const at = byKey.get(key);
      const styles = STYLE_OPS.indexOf(op.op) !== -1;
      if (at === undefined) {
        byKey.set(key, result.length);
        result.push(op);
      } else if (styles) {
        result[at] = Object.assign({}, op, {
          from: Object.assign({}, op.from, result[at].from),
          style: Object.assign({}, result[at].style, op.style),
        });
      } else {
        // the first write's `from`, as the cell held it before the log
        const folded = Object.assign({}, op, { from: result[at].from });
        if (written.has(op)) {
          written.set(folded, written.get(op)!);
        }
        result[at] = folded;
      }
      if (styles) {
        byKey.forEach((index, other) => {
          const earlier = result[index];
          if (
            other !== key &&
            STYLE_OPS.indexOf(earlier.op) !== -1 &&
            overlaps(earlier, op)
          ) {
            byKey.delete(other);
          }
        });
      }
    }
  }
  return result;
}
