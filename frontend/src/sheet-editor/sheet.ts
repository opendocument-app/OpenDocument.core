// The editor of one sheet: its parts, put together, and what the page asks of
// it. `sheet-ops.ts` makes one for every sheet of the page.

import type { Op } from "../odr.ts";
import { CellWriter } from "./cell-writes.ts";
import { EditedSheet } from "./edited-sheet.ts";
import { Formatting } from "./formatting.ts";
import { Formulas } from "./formulas.ts";
import { Gestures } from "./gestures.ts";
import { SheetLog } from "./log.ts";
import { STRUCTURE_OPS, STYLE_OPS } from "./ops.ts";
import { CellOverlay } from "./overlay.ts";
import { SelectionReport } from "./selection-report.ts";
import type { WorkbookEditor } from "./workbook-editor.ts";
import { Structure } from "./structure.ts";

export class SheetEditor {
  readonly sheet: EditedSheet;
  readonly formulas: Formulas;
  readonly writer: CellWriter;
  readonly overlay: CellOverlay;
  readonly selection: SelectionReport;
  readonly formatting: Formatting;
  readonly structure: Structure;
  readonly gestures: Gestures;

  constructor(page: WorkbookEditor, element: HTMLElement) {
    const sheet = new EditedSheet(page, element);
    const log = new SheetLog(sheet, (move) => {
      this.replay(move);
    });
    this.sheet = sheet;
    this.formulas = new Formulas(sheet, log);
    this.writer = new CellWriter(sheet, log, this.formulas);
    this.overlay = new CellOverlay(sheet, this.formulas, this.writer);
    this.selection = new SelectionReport(sheet, this.overlay);
    this.formatting = new Formatting(sheet, log, this.overlay, this.selection);
    this.structure = new Structure(
      sheet,
      log,
      this.formulas,
      this.overlay,
      this.selection,
    );
    this.gestures = new Gestures(
      sheet,
      this.writer,
      this.overlay,
      this.formatting,
      this.structure,
    );
  }

  /// An undo and a redo are the same move on the page; the log tells them
  /// apart.
  private replay(move: () => void) {
    this.overlay.close();
    move();
    this.sheet.page.editors.repaintAll();
    this.sheet.editing.changed();
    this.selection.report(true);
  }

  /// Takes the marks of the editor off the page.
  clearMarks() {
    this.formulas.clearStale();
    this.sheet.outline(null);
  }

  /// Applies another participant's @p op to this sheet; false where it cannot.
  applyRemote(op: Op): boolean {
    const axis = STRUCTURE_OPS[op.op];
    if (axis !== undefined) {
      return this.structure.applyRemote(op, axis);
    }
    if (op.op === "setCell") {
      return this.writer.applyRemote(op);
    }
    return STYLE_OPS.includes(op.op) && this.formatting.applyRemote(op);
  }

  enable() {
    this.formulas.load();
    this.selection.report(true);
    this.overlay.wait();
    this.sheet.refuseWholeCut();
  }
}
