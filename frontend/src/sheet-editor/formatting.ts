// Formatting cells, rows and columns.

import type { FormatStyle, ToggleProperty } from "../../page-api";
import type { MadeCells, Op, SelectedCell } from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import type { SheetLog } from "./log.ts";
import type { CellOverlay } from "./overlay.ts";
import type { SelectionReport } from "./selection-report.ts";
import {
  TOGGLES,
  internedStyles,
  paintCell,
  restore,
  snapshot,
  statedAlign,
  statedColor,
  styleOf,
  valid,
} from "./styles.ts";
import type { CellStyle, SheetToggle, StyledNode } from "./styles.ts";

export class Formatting {
  private readonly sheet: EditedSheet;
  private readonly log: SheetLog;
  private readonly overlay: CellOverlay;
  private readonly selection: SelectionReport;

  constructor(
    sheet: EditedSheet,
    log: SheetLog,
    overlay: CellOverlay,
    selection: SelectionReport,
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
      pin?.cell === null &&
      pin.column !== null &&
      pin.row !== null &&
      this.sheet.mode.isEnabled() &&
      this.sheet.mode.isEditable()
    ) {
      made = this.sheet.api.materialize(pin.column, pin.row);
      if (made === null) {
        this.sheet.refuse("unsupportedEdit", pin.column, pin.row);
        return false;
      }
      this.sheet.api.pin({ column: pin.column, row: pin.row });
    }
    const done = this.formatCells(style, made);
    if (!done && made !== null) {
      this.sheet.api.unmaterialize(made);
    }
    return done;
  }

  /// A mixed selection turns on, as Word does.
  toggle(property: ToggleProperty) {
    if (!TOGGLES.includes(property)) {
      return this.sheet.deny("unsupportedEdit");
    }
    const style: FormatStyle = {};
    style[property as SheetToggle] =
      this.selection.summary()[property as SheetToggle] !== true;
    return this.format(style);
  }

  /// Applies another participant's style @p op; false where it cannot.
  applyRemote(op: Op) {
    if (!this.sheet.page.takesStyles || !valid(op.style)) {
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
    this.paint(this.cellsOf(op), op.style, [op], made);
    return true;
  }

  /// States @p style on every selected cell as one undo step. A lock refuses
  /// a value, not a style.
  private formatCells(style: FormatStyle, made: MadeCells | null) {
    this.overlay.finish();
    if (!this.sheet.takesEdit()) {
      return false;
    }
    const cells = this.sheet.api.selectedCells();
    if (
      !this.sheet.page.takesStyles ||
      cells.length === 0 ||
      Object.keys(style).length === 0 ||
      !valid(style)
    ) {
      return this.sheet.deny("unsupportedEdit");
    }
    const ops: Op[] = [];
    const interned =
      style.color === undefined && style.align === undefined
        ? null
        : internedStyles(this.sheet.page.context.styles());
    const before = (cell: HTMLElement) => {
      const shown = styleOf(cell);
      if (interned !== null) {
        shown.color = statedColor(cell, interned);
        shown.align = statedAlign(cell, interned);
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
    this.paint(cells, style, ops, made);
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
    op.style = { ...style };
    return op;
  }

  /// The cells @p op names: one, or each of a row or column the page shows.
  private cellsOf(op: Op) {
    const api = this.sheet.api;
    const extent = api.extent();
    return api.cellsIn(
      op.op === "setRowStyle"
        ? [0, extent.columns - 1]
        : [op.column, op.column],
      op.op === "setColumnStyle"
        ? Array.from({ length: extent.rows }, (_, row) => row)
        : [op.row],
    );
  }

  /// Paints @p style on @p cells as one step of @p ops, which owns the rows and
  /// columns @p made for it.
  private paint(
    cells: SelectedCell[],
    style: FormatStyle,
    ops: Op[],
    made: MadeCells | null,
  ) {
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
      made,
    );
    reflow();
    this.sheet.editing.changed();
  }
}
