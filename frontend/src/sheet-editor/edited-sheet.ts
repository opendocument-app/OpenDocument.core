// The sheet an editor works on, as its parts share it: its table, its place
// among the sheets, what of it the page leaves out, and its refusals.

import type { EditRefusedReason } from "../../page-api";
import type { CellValue, Sheet, SheetExtent } from "../odr.ts";
import type { Stop } from "../lifecycle.ts";
import { statedName } from "./ops.ts";
import type { SheetEditing } from "./sheet-editing.ts";

export class EditedSheet {
  /// what it shares with the other sheets
  readonly page: SheetEditing;
  readonly table: HTMLElement;
  /// this sheet's part of `spreadsheet`
  readonly api: Sheet;
  /// where the sheet is among the sheets, which an op names
  index: number;
  /// what the rendered reads and names call it, wherever it moves
  readonly id: number;
  /// The extent of the whole sheet, stated only where the page renders less.
  readonly cut: SheetExtent | null;

  private outlined: HTMLElement | null = null;
  private outlinedTimer: Stop | null = null;

  constructor(page: SheetEditing, table: HTMLElement) {
    this.page = page;
    this.table = table;
    this.api = page.parts.sheets!.of(table)!;
    this.index = Number(table.getAttribute("data-odr-sheet") || 0);
    this.id = this.index;
    const stated = table.getAttribute("data-odr-cut");
    if (stated === null) {
      this.cut = null;
    } else {
      const extent = stated.split(",").map(Number);
      this.cut = { columns: extent[0], rows: extent[1] };
    }
  }

  get editing() {
    return this.page.parts.editing;
  }

  /// What a host calls too.
  get mode() {
    return this.page.api.editing;
  }

  /// The name of the sheet, as the file spells it.
  name() {
    return statedName(this.table);
  }

  /// The outline a refusal paints, so a host wiring nothing is not silent.
  outline(cell: HTMLElement | null) {
    if (this.outlined !== null) {
      this.outlined.classList.remove("odr-sheet-refused");
    }
    if (this.outlinedTimer !== null) {
      this.outlinedTimer();
    }
    this.outlined = cell;
    if (cell === null) {
      return;
    }
    cell.classList.add("odr-sheet-refused");
    this.outlinedTimer = this.page.context.timeout(() => {
      cell.classList.remove("odr-sheet-refused");
      this.outlined = null;
    }, 700);
  }

  /// The outline answers every tap; `Host.refuse` drops the repeated event.
  refuse(reason: EditRefusedReason, column: number, row: number) {
    this.outline(this.api.cellAt(column, row));
    this.editing.refuse(reason, { sheet: this.index, column, row });
  }

  /// Refuses a move to a position the sheet has and the page does not.
  refuseCut(column: number, row: number) {
    if (
      this.cut !== null &&
      column >= 0 &&
      row >= 0 &&
      column < this.cut.columns &&
      row < this.cut.rows &&
      this.api.cellAt(column, row) === null
    ) {
      this.editing.refuse("sheetCut", {
        sheet: this.index,
        column,
        row,
        columns: this.cut.columns,
        rows: this.cut.rows,
      });
    }
  }

  /// Tells the host of what the page does not show, where that is some.
  refuseWholeCut() {
    if (this.cut !== null) {
      this.editing.refuse("sheetCut", {
        sheet: this.index,
        columns: this.cut.columns,
        rows: this.cut.rows,
      });
    }
  }

  /// What a cell holds as the evaluator reads it, from what the page shows.
  shownValue(cell: Element, column: number, row: number): CellValue {
    const type = cell.getAttribute("data-odr-type");
    const value = this.api.valueAt(column, row)!;
    if (type === "boolean") {
      return {
        type: "boolean",
        number: cell.getAttribute("data-odr-value") === "1" ? 1 : 0,
        text: value.text!,
      };
    }
    // without a text it is empty, and its formula computes as one without a
    // result
    if (type === "error" && value.type !== "empty") {
      return { type: "error", text: value.text! };
    }
    return value;
  }
}
