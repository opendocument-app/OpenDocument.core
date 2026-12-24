// Formatting cells, rows and columns.

import type { FormatStyle, ToggleProperty } from "../../page-api";
import type { Op, SelectedCell } from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import type { SheetLog } from "./log.ts";
import type { CellOverlay } from "./overlay.ts";
import type { SheetSelection } from "./selection.ts";
import {
  TOGGLES,
  internedColors,
  paintCell,
  restore,
  snapshot,
  statedColor,
  styleOf,
  valid,
} from "./styles.ts";
import type { CellStyle, SheetToggle, StyledNode } from "./styles.ts";

export class Formatting {
  private readonly sheet: EditedSheet;
  private readonly log: SheetLog;
  private readonly overlay: CellOverlay;
  private readonly selection: SheetSelection;

  constructor(
    sheet: EditedSheet,
    log: SheetLog,
    overlay: CellOverlay,
    selection: SheetSelection,
  ) {
    this.sheet = sheet;
    this.log = log;
    this.overlay = overlay;
    this.selection = selection;
  }

  /// Formats the selection; on an empty cell of the grid past the content,
  /// its rows and columns are made first, and the step owns them as an
  /// edit's does (`spreadsheet-editing.md` decision 14). A style
  /// `formatCells` refuses takes them away again.
  format(style: FormatStyle) {
    const pin = this.sheet.api.pinned();
    let made = null;
    if (
      pin !== null &&
      pin.cell === null &&
      pin.column !== null &&
      pin.row !== null &&
      this.sheet.editing.isEnabled() &&
      this.sheet.editing.isEditable()
    ) {
      made = this.sheet.api.materialize(pin.column, pin.row);
      if (made === null) {
        this.sheet.refuse("unsupportedEdit", pin.column, pin.row);
        return false;
      }
      this.sheet.api.pin({ column: pin.column, row: pin.row });
    }
    const steps = this.sheet.page.history.entries.length;
    const done = this.formatCells(style);
    if (made !== null) {
      if (done && this.sheet.page.history.entries.length > steps) {
        const entry =
          this.sheet.page.history.entries[
            this.sheet.page.history.entries.length - 1
          ];
        const undo = entry.undo;
        const redo = entry.redo;
        entry.undo = () => {
          undo();
          this.sheet.api.unmaterialize(made);
        };
        entry.redo = () => {
          this.sheet.api.rematerialize(made);
          redo();
        };
      } else {
        this.sheet.api.unmaterialize(made);
      }
    }
    return done;
  }

  /// A mixed selection turns on, as Word does.
  toggle(property: ToggleProperty) {
    if (TOGGLES.indexOf(property) === -1) {
      this.sheet.editing.refuse("unsupportedEdit", { sheet: this.sheet.index });
      return false;
    }
    const style: FormatStyle = {};
    style[property as SheetToggle] =
      this.selection.summary()[property as SheetToggle] !== true;
    return this.format(style);
  }

  /// Applies another participant's style @p op; false where it cannot.
  apply(op: Op) {
    if (!this.sheet.page.values.styles || !valid(op.style)) {
      return false;
    }
    const api = this.sheet.api;
    let made = null;
    if (op.op === "setCellStyle" && api.cellAt(op.column, op.row) === null) {
      made = api.materialize(op.column, op.row);
      if (made === null) {
        return false;
      }
    }
    this.paint(this.cellsOf(op), op.style, [op]);
    if (made !== null) {
      const entry =
        this.sheet.page.history.entries[
          this.sheet.page.history.entries.length - 1
        ];
      const undo = entry.undo;
      entry.undo = () => {
        undo();
        api.unmaterialize(made);
      };
    }
    return true;
  }

  /// States @p style on every selected cell as one undo step. A lock refuses
  /// a value, not a style.
  private formatCells(style: FormatStyle) {
    this.overlay.finish();
    if (!this.sheet.editing.isEnabled()) {
      return false;
    }
    if (!this.sheet.editing.isEditable()) {
      this.sheet.editing.refuse("readOnly", { sheet: this.sheet.index });
      return false;
    }
    if (!this.sheet.page.values.styles) {
      this.sheet.editing.refuse("unsupportedEdit", { sheet: this.sheet.index });
      return false;
    }
    const cells = this.sheet.api.selectedCells();
    if (
      cells.length === 0 ||
      Object.keys(style).length === 0 ||
      !valid(style)
    ) {
      this.sheet.editing.refuse("unsupportedEdit", { sheet: this.sheet.index });
      return false;
    }
    const ops: Op[] = [];
    const interned =
      style.color === undefined
        ? null
        : internedColors(this.sheet.page.context.outer);
    const before = (cell: HTMLElement) => {
      const shown = styleOf(cell);
      if (interned !== null) {
        shown.color = statedColor(cell, interned);
      }
      return shown;
    };
    // a header stands for its whole row or column, past the rendered extent
    const pin = this.sheet.api.pinned()!;
    const header = pin.row === null || pin.column === null;
    if (header) {
      const op = this.styleOp(
        pin.row === null ? "setColumnStyle" : "setRowStyle",
        pin.column,
        pin.row,
        style,
        before(cells[0].cell),
      );
      // `from` is one style for all of the cells
      const uniform = cells.every((at) => {
        const held = before(at.cell);
        return Object.keys(op.from).every(
          (key) => held[key as keyof CellStyle] === op.from[key],
        );
      });
      ops.push(this.log.noted(op, uniform));
    } else {
      cells.forEach((at) => {
        ops.push(
          this.styleOp(
            "setCellStyle",
            at.column,
            at.row,
            style,
            before(at.cell),
          ),
        );
      });
    }
    this.paint(cells, style, ops);
    this.selection.report(true);
    return true;
  }

  /// A style op on a cell, or on a row or a column where @p column or @p row
  /// is null. @p shown is the style the cell, or the first cell of the row or
  /// column, had before; the op's `from` takes @p style's keys from it.
  private styleOp(
    kind: "setCellStyle" | "setRowStyle" | "setColumnStyle",
    column: number | null,
    row: number | null,
    style: FormatStyle,
    shown: CellStyle,
  ) {
    const op: Op = { op: kind, sheet: this.sheet.index };
    if (column !== null) {
      op.column = column;
    }
    if (row !== null) {
      op.row = row;
    }
    op.from = {};
    Object.keys(style).forEach((key) => {
      op.from[key] = shown[key as keyof CellStyle];
    });
    // the wire has no unsized cell
    if (op.from.size === null) {
      op.from.size = "11pt";
    }
    op.style = Object.assign({}, style);
    return op;
  }

  /// The cells @p op names: one, or each of a row or column the page shows.
  /// A cell of the grid past the content is made, and the step owns it.
  private cellsOf(op: Op): SelectedCell[] {
    if (op.op === "setCellStyle") {
      const cell = this.sheet.api.cellAt(op.column, op.row);
      return cell === null ? [] : [{ cell, column: op.column, row: op.row }];
    }
    const extent = this.sheet.api.extent();
    const result: SelectedCell[] = [];
    const seen = new Set<HTMLTableCellElement>();
    const length = op.op === "setRowStyle" ? extent.columns : extent.rows;
    for (let i = 0; i < length; ++i) {
      const column = op.op === "setRowStyle" ? i : op.column;
      const row = op.op === "setRowStyle" ? op.row : i;
      const at = this.sheet.api.cellAt(column, row);
      if (at !== null && !seen.has(at)) {
        seen.add(at);
        result.push({ cell: at, column, row });
      }
    }
    return result;
  }

  /// Paints @p style on @p cells as one step of @p ops.
  private paint(cells: SelectedCell[], style: FormatStyle, ops: Op[]) {
    const befores: StyledNode[][] = [];
    const afters: StyledNode[][] = [];
    const rows = new Set<number>();
    cells.forEach((at) => {
      befores.push(snapshot(at.cell));
      paintCell(at.cell, style, this.sheet.editing.automaticColor);
      afters.push(snapshot(at.cell));
      rows.add(at.row);
    });
    const reflow = () => {
      this.sheet.api.reflowRows(Array.from(rows));
    };
    this.log.add(
      ops,
      () => {
        befores.forEach(restore);
        reflow();
      },
      () => {
        afters.forEach(restore);
        reflow();
      },
    );
    reflow();
    this.sheet.editing.changed();
  }
}
