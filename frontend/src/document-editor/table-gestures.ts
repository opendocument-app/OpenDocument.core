// Inserting and removing tables, rows and columns at the caret.

import type {
  InsertTableLinesRequest,
  InsertTableRequest,
} from "../../page-api";
import { besideRuns, isCollapsed, leadsNothing } from "./caret.ts";
import type { Span } from "./caret.ts";
import { listOf } from "./lists.ts";
import { runsOf } from "./model.ts";
import { deleteCellsAt, tableGrid } from "./tables.ts";
import { isCount } from "./values.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

// the most rows and columns a table takes
const MOST = { row: 1000, column: 63 };

/// The cell @p at starts in and its table; null outside a table whose rows and
/// columns can change, as on a slide.
export function cellAt(at: Span | null) {
  const cell = at?.start.paragraph?.closest("td") ?? null;
  const table = cell?.closest("table") ?? null;
  return cell === null ||
    table === null ||
    !table.hasAttribute("data-odr-id") ||
    table.closest("[data-odr-page]") !== null
    ? null
    : { cell, table };
}

export class TableGestures extends Part<DocumentEditor> {
  /// A table of @p request `{rows, columns}` (2 by 2) at the caret, as Word
  /// puts one: before the paragraph the caret opens, else before the half a
  /// split there leaves after it; the caret goes into its first cell. Only
  /// the body takes one.
  insertTable(request: InsertTableRequest) {
    const rows = request.rows ?? 2;
    const columns = request.columns ?? 2;
    const detail = { rows, columns };
    if (!this.owner.objectGestures.structureAllowed(detail, "table")) {
      return false;
    }
    const at = this.owner.caret.insertSpan();
    const paragraph = at === null ? null : at.start.paragraph;
    if (
      !isCount(rows, 1, MOST.row) ||
      !isCount(columns, 1, MOST.column) ||
      paragraph === null ||
      listOf(paragraph) !== null ||
      paragraph.closest("td, [data-odr-page], .odr-text-frame") !== null
    ) {
      this.parts.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    this.owner.history.beginGesture();
    const runs = runsOf(paragraph);
    const opens =
      isCollapsed(at!) &&
      (at!.start.run === null
        ? leadsNothing(paragraph)
        : at!.start.run === runs[0] && at!.start.offset === 0);
    let before = opens ? paragraph : null;
    if (before === null) {
      const split = this.owner.edits.splitAt(at!);
      if (split === null) {
        this.owner.model.refuse("range", at);
        return false;
      }
      before = split.paragraph;
    }
    const made = this.owner.history.perform(
      this.owner.tables.insertTableBefore(before, rows, columns),
    );
    this.owner.edits.restore(
      besideRuns(made.element.querySelector<HTMLElement>("x-p")!),
    );
    return true;
  }

  /// Inserts rows or columns, `request.count` of them (1 by default), before
  /// the caret's cell or after it with `request.after`; or removes those the
  /// caret's cell spans.
  changeLines(
    lines: "row" | "column",
    change: "insert" | "remove",
    request?: InsertTableLinesRequest | null,
  ) {
    return this.owner.composition.apart(() => {
      const rows = lines === "row";
      const inserts = change === "insert";
      const count = request?.count ?? 1;
      const detail = { rows, count };
      if (!this.owner.objectGestures.structureAllowed(detail, "table")) {
        return false;
      }
      const at = cellAt(this.owner.caret.spanOf({}));
      const cell = at?.cell;
      const table = at?.table;
      let grid = table === undefined ? null : tableGrid(table);
      if (
        grid === null ||
        !isCount(
          count,
          1,
          inserts
            ? MOST[lines] - (rows ? grid.length : grid[0].length)
            : Infinity,
        )
      ) {
        this.parts.editing.refuse("unsupportedEdit", detail);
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
        ? (rows
            ? this.owner.tables.insertRowsAt
            : this.owner.tables.insertColumnsAt)(
            table!,
            request?.after ? start + span : start,
            count,
          )
        : deleteCellsAt(table!, rows, start, span);
      if (step === null) {
        this.parts.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      this.owner.history.beginGesture();
      this.owner.history.perform(step);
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
            ? this.owner.removed.byId(made[0])
            : cell!.querySelector<HTMLElement>("x-p");
      }
      this.owner.edits.restore(besideRuns(landing!));
      return true;
    });
  }

  /// Removes the table the caret is in, with the frame it is all of.
  readonly removeTable = () =>
    this.owner.composition.apart(() => {
      const table = this.owner.caret.selectedIn("table[data-odr-id]");
      if (table === null) {
        this.owner.model.refuse("range", null);
        return false;
      }
      const range = document.createRange();
      range.selectNode(table);
      return this.owner.objectGestures.removeWhole(
        this.owner.caret.wholeIn(range)!,
      );
    });

  /// Puts the caret into the cell after @p cell, or before it with @p back;
  /// past the last cell a row is added, as Word does.
  moveToCell(cell: HTMLTableCellElement, back: boolean) {
    const table = cell.closest("table")!;
    const cells: HTMLTableCellElement[] = [];
    for (const row of table.rows) {
      cells.push(...row.cells);
    }
    const by = back ? -1 : 1;
    let at = cells.indexOf(cell) + by;
    // a cell may hold no paragraph a caret goes into
    while (cells[at]?.querySelector("x-p") === null) {
      at += by;
    }
    const next = cells[at];
    if (next === undefined) {
      if (!back) {
        this.changeLines("row", "insert", { after: true });
      }
      return;
    }
    this.owner.composition.finishComposition();
    this.owner.model.withView(() => {
      this.owner.edits.restore(
        besideRuns(next.querySelector<HTMLElement>("x-p")!),
      );
      return true;
    });
  }
}
