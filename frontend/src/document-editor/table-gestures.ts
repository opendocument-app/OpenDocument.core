// Inserting and removing tables, rows and columns at the caret.

import { odr } from "../odr.ts";
import type {
  InsertTableLinesRequest,
  InsertTableRequest,
} from "../../page-api";
import {
  isCollapsed,
  leadsNothing,
  rangeOf,
  selectedIn,
  wholeIn,
} from "./caret.ts";
import { finishComposition, recordWritten } from "./composition.ts";
import { restore, splitAt } from "./edits.ts";
import { removeWhole, structureAllowed } from "./gestures.ts";
import { perform } from "./history.ts";
import { listOf } from "./lists.ts";
import { refuse, runsOf, withView } from "./model.ts";
import { byId } from "./removed.ts";
import { state } from "./state.ts";
import {
  deleteCellsAt,
  insertColumnsAt,
  insertRowsAt,
  insertTableBefore,
  tableGrid,
} from "./tables.ts";

/// A table of @p request `{rows, columns}` (2 by 2) at the caret, as Word
/// puts one: before the paragraph the caret opens, else before the half a
/// split there leaves after it; the caret goes into its first cell. Only
/// the body takes one.
export function insertTable(request: InsertTableRequest) {
  const rows = request.rows === undefined ? 2 : request.rows;
  const columns = request.columns === undefined ? 2 : request.columns;
  const detail = { rows, columns };
  if (!structureAllowed(detail, "table")) {
    return false;
  }
  const counts = [
    [rows, 1000],
    [columns, 63],
  ];
  const at = rangeOf({});
  const paragraph = at === null ? null : at.start.paragraph;
  if (
    !counts.every(
      (count) =>
        typeof count[0] === "number" &&
        count[0] === Math.floor(count[0]) &&
        count[0] >= 1 &&
        count[0] <= count[1],
    ) ||
    paragraph === null ||
    listOf(paragraph) !== null ||
    paragraph.closest("td, [data-odr-page], .odr-text-frame") !== null
  ) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  state.gesture += 1;
  const runs = runsOf(paragraph);
  const opens =
    isCollapsed(at!) &&
    (at!.start.run === null
      ? leadsNothing(paragraph)
      : at!.start.run === runs[0] && at!.start.offset === 0);
  let before = opens ? paragraph : null;
  if (before === null) {
    const split = splitAt(at!);
    if (split === null) {
      refuse(null, "range", at);
      return false;
    }
    before = split.paragraph;
  }
  const made = perform(insertTableBefore(before, rows, columns));
  restore({
    paragraph: made.element.querySelector<HTMLElement>("x-p")!,
    run: null,
    offset: 0,
  });
  return true;
}

/// Inserts rows (@p rows) or columns, `request.count` of them (1 by
/// default), before the caret's cell or after it with `request.after`; or
/// removes the rows or columns the caret's cell spans.
export function tableGesture(
  rows: boolean,
  inserts: boolean,
  request?: InsertTableLinesRequest | null,
) {
  finishComposition();
  return withView(() => {
    recordWritten();
    request = request || {};
    const count = request.count === undefined ? 1 : request.count;
    const detail = { rows, count };
    if (!structureAllowed(detail, "table")) {
      return false;
    }
    const at = rangeOf({});
    const paragraph = at === null ? null : at.start.paragraph;
    const cell = paragraph === null ? null : paragraph.closest("td");
    const table = cell === null ? null : cell.closest("table");
    let grid =
      table === null ||
      !table.hasAttribute("data-odr-id") ||
      table.closest("[data-odr-page]") !== null
        ? null
        : tableGrid(table);
    const limit = rows ? 1000 : 63;
    if (
      grid === null ||
      typeof count !== "number" ||
      count !== Math.floor(count) ||
      count < 1 ||
      (inserts && count > limit - (rows ? grid.length : grid[0].length))
    ) {
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    let row = null as number | null;
    let column = null as number | null;
    grid.forEach((line, r) => {
      line.forEach((owner, c) => {
        if (row === null && owner.cell === cell) {
          row = r;
          column = c;
        }
      });
    });
    const start = (rows ? row : column)!;
    const span = rows ? cell!.rowSpan : cell!.colSpan;
    const step = inserts
      ? (rows ? insertRowsAt : insertColumnsAt)(
          table!,
          request.after ? start + span : start,
          count,
        )
      : deleteCellsAt(table!, rows, start, span);
    if (step === null) {
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    state.gesture += 1;
    perform(step);
    const made = step.ops[0].paragraphs;
    let landing: HTMLElement | null = null;
    if (!inserts) {
      grid = tableGrid(table!)!;
      landing =
        grid[Math.min(row!, grid.length - 1)][
          Math.min(column!, grid[0].length - 1)
        ].cell.querySelector<HTMLElement>("x-p");
    } else {
      landing =
        made.length > 0
          ? byId(made[0])
          : cell!.querySelector<HTMLElement>("x-p");
    }
    restore({ paragraph: landing!, run: null, offset: 0 });
    return true;
  });
}

/// Removes the table the caret is in, with the frame it is all of.
export function removeTable() {
  finishComposition();
  return withView(() => {
    recordWritten();
    const table = selectedIn("table[data-odr-id]");
    if (table === null) {
      refuse(null, "range", null);
      return false;
    }
    const range = document.createRange();
    range.selectNode(table);
    return removeWhole(wholeIn(range)!);
  });
}

/// Puts the caret into the cell after @p cell, or before it with @p back;
/// past the last cell a row is added, as Word does.
export function moveToCell(cell: HTMLTableCellElement, back: boolean) {
  const table = cell.closest("table")!;
  const cells: HTMLTableCellElement[] = [];
  for (let r = 0; r < table.rows.length; ++r) {
    cells.push(...table.rows[r].cells);
  }
  const by = back ? -1 : 1;
  let at = cells.indexOf(cell) + by;
  // a cell may hold no paragraph a caret goes into
  while (cells[at] !== undefined && cells[at].querySelector("x-p") === null) {
    at += by;
  }
  const next = cells[at];
  if (next === undefined) {
    if (!back) {
      tableGesture(true, true, { after: true });
    }
    return;
  }
  finishComposition();
  withView(() => {
    restore({
      paragraph: next.querySelector<HTMLElement>("x-p")!,
      run: null,
      offset: 0,
    });
    return true;
  });
}
