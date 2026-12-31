// The editor of one sheet: its parts, put together, and what the page asks of
// it. `sheets.ts` makes one for every sheet of the page.

import type {
  CellSelection,
  FormatStyle,
  SheetOptions,
  ToggleProperty,
} from "../../page-api";
import type { Op, Sheet } from "../odr.ts";
import { Cells } from "./cells.ts";
import { EditedSheet } from "./edited-sheet.ts";
import { Formatting } from "./formatting.ts";
import { Formulas } from "./formulas.ts";
import { Gestures } from "./gestures.ts";
import { SheetLog } from "./log.ts";
import { STRUCTURE_OPS, STYLE_OPS } from "./ops.ts";
import { CellOverlay } from "./overlay.ts";
import type { Resume } from "./overlay.ts";
import type { MovedReader } from "./readers.ts";
import { SheetSelection } from "./selection.ts";
import type { SheetEditing } from "./sheet-editing.ts";
import { Structure } from "./structure.ts";

export class SheetEditor {
  readonly sheet: Sheet;
  private readonly edited: EditedSheet;
  private readonly formulas: Formulas;
  private readonly cells: Cells;
  private readonly overlay: CellOverlay;
  private readonly selection: SheetSelection;
  private readonly formatting: Formatting;
  private readonly structure: Structure;
  private readonly gestures: Gestures;

  constructor(page: SheetEditing, table: HTMLElement) {
    const sheet = new EditedSheet(page, table);
    const log = new SheetLog(sheet, (move) => {
      this.replay(move);
    });
    this.sheet = sheet.api;
    this.edited = sheet;
    this.formulas = new Formulas(sheet, log);
    this.cells = new Cells(sheet, log, this.formulas);
    this.overlay = new CellOverlay(sheet, this.formulas, this.cells);
    this.selection = new SheetSelection(sheet, this.overlay);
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
      this.cells,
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
    this.edited.page.editors.repaintAll();
    this.edited.editing.changed();
    this.selection.report(true);
  }

  index() {
    return this.edited.index;
  }

  id() {
    return this.edited.id;
  }

  place(index: number) {
    this.edited.index = index;
  }

  isOpen() {
    return this.overlay.isOpen();
  }

  finish() {
    this.overlay.finish();
  }

  pending(): Op[] {
    return this.overlay.pending();
  }

  takeGiven() {
    this.overlay.takeGiven();
  }

  suspend(moves: boolean): Resume {
    return this.overlay.suspend(moves);
  }

  close() {
    this.overlay.close();
  }

  /// Takes the marks of the editor off the page.
  clearMarks() {
    this.formulas.clearStale();
    this.edited.outline(null);
  }

  /// Applies another participant's @p op to this sheet; false where it cannot.
  apply(op: Op): boolean {
    const axis = STRUCTURE_OPS[op.op];
    if (axis !== undefined) {
      return this.structure.apply(op, axis);
    }
    if (op.op === "setCell") {
      return this.cells.apply(op);
    }
    return STYLE_OPS.includes(op.op) && this.formatting.apply(op);
  }

  presence() {
    return this.selection.presence();
  }

  resolveSelection(selection: CellSelection) {
    return this.selection.resolveSelection(selection);
  }

  captureFormulas() {
    this.formulas.readersOf();
  }

  loadFormulas() {
    return this.formulas.load();
  }

  linked() {
    return this.formulas.linked();
  }

  repaint(entries?: MovedReader[]) {
    this.formulas.repaint(entries);
  }

  setOptions(value: Partial<SheetOptions> | null) {
    this.gestures.setOptions(value);
  }

  getOptions() {
    return this.gestures.getOptions();
  }

  lockAt(column: number, row: number) {
    return this.cells.lockAt(column, row);
  }

  refuseAt(column: number, row: number) {
    return this.cells.refuseAt(column, row);
  }

  /// Opens the editor over a cell, as a double click does.
  editAt(column: number, row: number) {
    return this.overlay.edit(column, row, null);
  }

  format(style: FormatStyle) {
    return this.formatting.format(style);
  }

  toggle(property: ToggleProperty) {
    return this.formatting.toggle(property);
  }

  insertRows(where?: "above" | "below") {
    return this.structure.insertRows(where);
  }

  deleteRows() {
    return this.structure.edit("row", false, false);
  }

  insertColumns(where?: "left" | "right") {
    return this.structure.insertColumns(where);
  }

  deleteColumns() {
    return this.structure.edit("column", false, false);
  }

  enable() {
    this.formulas.load();
    this.selection.report(true);
    this.edited.refuseWholeCut();
  }

  committed() {
    this.formulas.committed();
  }
}
