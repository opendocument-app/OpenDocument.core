// Inserting and deleting rows and columns.

import { odr } from "../odr.ts";
import type { ColumnSlice, Op, Refusal, RowRun, TakenRows } from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import { captureFormulas } from "./editors.ts";
import type { Formulas } from "./formulas.ts";
import type { SheetLog } from "./log.ts";
import type { Axis } from "./ops.ts";
import type { CellOverlay } from "./overlay.ts";
import { cutsArray, runsOf } from "./ranges.ts";
import type { SheetSelection } from "./selection.ts";

export class Structure {
  private readonly sheet: EditedSheet;
  private readonly log: SheetLog;
  private readonly formulas: Formulas;
  private readonly overlay: CellOverlay;
  private readonly selection: SheetSelection;

  constructor(
    sheet: EditedSheet,
    log: SheetLog,
    formulas: Formulas,
    overlay: CellOverlay,
    selection: SheetSelection,
  ) {
    this.sheet = sheet;
    this.log = log;
    this.formulas = formulas;
    this.overlay = overlay;
    this.selection = selection;
  }

  /// Inserts as many rows as the selection spans, `above` it or `below` it.
  insertRows(where?: "above" | "below") {
    if (where !== undefined && where !== "above" && where !== "below") {
      odr.editing.refuse("unsupportedEdit", { sheet: this.sheet.index });
      return false;
    }
    return this.edit("row", true, where === "below");
  }

  /// Inserts as many columns as the selection spans, `left` of it or `right`
  /// of it.
  insertColumns(where?: "left" | "right") {
    if (where !== undefined && where !== "left" && where !== "right") {
      odr.editing.refuse("unsupportedEdit", { sheet: this.sheet.index });
      return false;
    }
    return this.edit("column", true, where === "right");
  }

  /// Edits the selected rows or columns as one undo step; @p after inserts
  /// after the selection. Captures formulas before the first structural edit.
  edit(axis: Axis, insert: boolean, after: boolean) {
    this.overlay.finish();
    if (!odr.editing.isEnabled()) {
      return false;
    }
    if (!odr.editing.isEditable()) {
      odr.editing.refuse("readOnly", { sheet: this.sheet.index });
      return false;
    }
    this.formulas.readersOf();
    const range = this.sheet.api.selection();
    const span =
      range === null ? null : axis === "row" ? range.rows : range.columns;
    const index = span === null ? null : after ? span[1] + 1 : span[0];
    const rows = axis === "row" ? this.sheet.api.selectedRows() : [];
    const count =
      span === null
        ? 0
        : axis === "row"
          ? rows.length
          : insert
            ? span[1] - span[0] + 1
            : Math.min(span[1] + 1, this.sheet.api.extent().columns) - span[0];
    // the grid past the content is empty: nothing moves, nothing to record
    if (
      index !== null &&
      (axis === "row"
        ? this.sheet.api.inGrid(0, index)
        : this.sheet.api.inGrid(index, 0))
    ) {
      return true;
    }
    const runs =
      insert || axis === "column" || index === null
        ? [{ index, count }]
        : runsOf(rows.filter((row) => !this.sheet.api.inGrid(0, row)));
    const entries = this.formulas.moved();
    const cuts = runs.some(
      (run) =>
        run.index !== null &&
        entries.some((entry) =>
          cutsArray(entry, axis, run.index!, run.count, insert),
        ),
    );
    if (
      count < 1 ||
      cuts ||
      !this.moveLines(axis, insert, runs as RowRun[], after)
    ) {
      const detail: Refusal = { sheet: this.sheet.index };
      detail[axis] = index;
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    this.selection.report(true);
    return true;
  }

  /// Applies another participant's @p op along @p axis; false where it cannot.
  apply(op: Op, axis: Axis) {
    this.formulas.readersOf();
    // the grid past the content is empty: nothing moves
    const index = op[axis];
    const api = this.sheet.api;
    if (axis === "row" ? api.inGrid(0, index) : api.inGrid(index, 0)) {
      return true;
    }
    return this.moveLines(axis, op.op.indexOf("insert") === 0, [
      { index, count: op.count },
    ]);
  }

  /// Inserts or deletes the rows or columns of @p runs as one step.
  private moveLines(
    axis: Axis,
    insert: boolean,
    runs: RowRun[],
    after?: boolean,
  ) {
    captureFormulas();
    const index = runs[0].index;
    const count = runs[0].count;
    let taken: ColumnSlice | TakenRows[] | HTMLTableRowElement[] | null;
    if (axis === "column") {
      taken = insert
        ? this.sheet.api.insertColumns(index, count)
        : this.sheet.api.deleteColumns(index, count);
    } else if (insert) {
      taken = this.sheet.api.insertRows(index, count, after);
      taken = taken === null ? null : [{ index, rows: taken }];
    } else {
      taken = this.sheet.api.deleteRuns(runs);
    }
    if (taken === null) {
      return false;
    }
    const takeOut = () => {
      if (axis === "column") {
        this.sheet.api.deleteColumns(index, count);
      } else {
        this.sheet.api.deleteRuns(runs);
      }
    };
    const putBack = () => {
      if (axis === "column") {
        this.sheet.api.restoreColumns(index, taken as ColumnSlice);
      } else {
        this.sheet.api.restoreRuns(taken as TakenRows[], after);
      }
    };
    this.log.addOps(
      runs.map((run) => {
        const op: Op = {
          op:
            (insert ? "insert" : "delete") +
            (axis === "row" ? "Rows" : "Columns"),
          sheet: this.sheet.index,
        };
        op[axis] = run.index;
        op.count = run.count;
        return op;
      }),
      insert ? takeOut : putBack,
      insert ? putBack : takeOut,
    );
    return true;
  }
}
