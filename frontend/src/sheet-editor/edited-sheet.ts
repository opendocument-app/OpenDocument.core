// The sheet an editor works on, as its parts share it: its element, its place
// among the sheets, what of it the page leaves out, and its refusals.

import type { EditRefusedReason } from "../../page-api";
import type { Sheet } from "../odr.ts";
import type { Stop } from "../lifecycle.ts";
import { statedName } from "./ops.ts";
import type { WorkbookEditor } from "./workbook-editor.ts";

export class EditedSheet {
  /// what it shares with the other sheets
  readonly page: WorkbookEditor;
  readonly element: HTMLElement;
  /// this sheet's part of `spreadsheet`
  readonly api: Sheet;
  /// where the sheet is among the sheets, which an op names
  index: number;
  /// what the rendered reads and names call it, wherever it moves
  readonly id: number;

  private outlined: HTMLElement | null = null;
  private outlinedTimer: Stop | null = null;

  constructor(page: WorkbookEditor, element: HTMLElement) {
    this.page = page;
    this.element = element;
    this.api = page.parts.sheets!.of(element)!;
    this.index = Number(element.getAttribute("data-odr-sheet") || 0);
    this.id = this.index;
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
    return statedName(this.element);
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

  /// Refuses an edit of the selection. Always false, for the caller to answer.
  deny(reason: EditRefusedReason) {
    this.editing.refuse(reason, { sheet: this.index });
    return false;
  }

  /// Whether the selection takes an edit; a page that is read-only tells so.
  takesEdit() {
    return (
      this.mode.isEnabled() && (this.mode.isEditable() || this.deny("readOnly"))
    );
  }

  /// Refuses a move to a position the sheet has and the page does not.
  refuseCut(column: number, row: number) {
    const cut = this.api.cut();
    if (
      cut !== null &&
      column >= 0 &&
      row >= 0 &&
      column < cut.columns &&
      row < cut.rows &&
      this.api.cellAt(column, row) === null
    ) {
      this.editing.refuse("sheetCut", {
        sheet: this.index,
        column,
        row,
        columns: cut.columns,
        rows: cut.rows,
      });
    }
  }

  /// Tells the host of what the page does not show, where that is some.
  refuseWholeCut() {
    const cut = this.api.cut();
    if (cut !== null) {
      this.editing.refuse("sheetCut", {
        sheet: this.index,
        columns: cut.columns,
        rows: cut.rows,
      });
    }
  }
}
