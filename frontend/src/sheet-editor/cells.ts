// Writing a value or a formula into a cell, and the locks that refuse one.

import type { EditRefusedReason } from "../../page-api";
import { odr } from "../odr.ts";
import type { CellValue, MadeCells, Op, SelectedCell } from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import type { Formulas } from "./formulas.ts";
import { noted } from "./log.ts";
import type { SheetLog, Step } from "./log.ts";
import { setAttribute } from "./styles.ts";
import { formulaOf, fromValue, same } from "./values.ts";
import type { CellFormula, WrittenValue } from "./values.ts";

export class Cells {
  private readonly sheet: EditedSheet;
  private readonly log: SheetLog;
  private readonly formulas: Formulas;

  constructor(sheet: EditedSheet, log: SheetLog, formulas: Formulas) {
    this.sheet = sheet;
    this.log = log;
    this.formulas = formulas;
  }

  /// The lock on the cell at (@p column, @p row), or null where it has none.
  lockAt(column: number, row: number): EditRefusedReason | null {
    const cell = this.sheet.api.cellAt(column, row);
    if (cell === null) {
      return null;
    }
    const lock = cell.getAttribute("data-odr-lock") as EditRefusedReason | null;
    // as `cell_lock` writes it for a page without the module
    if (
      lock === null &&
      this.formulas.evaluator === null &&
      cell.hasAttribute("data-odr-formula")
    ) {
      return "formula";
    }
    return lock;
  }

  /// Whether the cell at (@p column, @p row) refuses a write, which is also
  /// what tells the host.
  refuseAt(column: number, row: number) {
    if (!odr.editing.isEditable()) {
      this.sheet.refuse("readOnly", column, row);
      return true;
    }
    const lock = this.lockAt(column, row);
    if (lock !== null) {
      this.sheet.refuse(lock, column, row);
      return true;
    }
    return false;
  }

  valueBefore(column: number, row: number) {
    return fromValue(
      this.sheet.api.valueAt(column, row)!,
      formulaOf(this.sheet.api.cellAt(column, row)!),
    );
  }

  /// Whether the cell at a position holds @p value already.
  holds(column: number, row: number, value: WrittenValue) {
    const formula = formulaOf(this.sheet.api.cellAt(column, row)!).formula;
    return value.type === "formula"
      ? formula === value.formula
      : formula === null && same(this.sheet.api.valueAt(column, row)!, value);
  }

  /// Writes @p value at a position as one step. False where that changes
  /// nothing.
  write(
    column: number,
    row: number,
    value: WrittenValue,
    made?: MadeCells | null,
  ) {
    const step = this.change(column, row, value, made);
    if (step !== null) {
      this.log.addSteps([step]);
    }
    return step !== null;
  }

  /// Shows @p value at a position. The step it is, with the value it replaced
  /// in its op; null where nothing changes. A formula value states its
  /// expression in the syntax of the file, and shows nothing until it is
  /// computed. The rows and columns @p made for the cell go with its undo.
  private change(
    column: number,
    row: number,
    value: WrittenValue,
    made?: MadeCells | null,
  ): Step | null {
    const cell = this.sheet.api.cellAt(column, row);
    const before = this.sheet.api.valueAt(column, row);
    if (cell === null || before === null || this.holds(column, row, value)) {
      return null;
    }
    // the log replays from the formulas the file states
    this.formulas.readersOf();
    const formulaBefore = formulaOf(cell);
    const evaluator = this.formulas.evaluator!;
    const formula: CellFormula =
      value.type === "formula"
        ? {
            formula: value.formula,
            reads: evaluator.reads(
              value.formula,
              evaluator.namesAfter(this.log.coalesced()),
            ),
          }
        : { formula: null, reads: null };
    const shownBefore = this.sheet.shownValue(cell, column, row);
    const shown: CellValue =
      value.type === "formula" ? { type: "empty" } : value;
    const computed = this.formulas.computed;
    const computedBefore = computed.get(cell);

    // what a repaint computes for the cell, and what an undo puts back
    const apply = (
      state: CellFormula,
      show: CellValue,
      result: CellValue | undefined,
    ) => {
      if (!this.sheet.api.showValue(column, row, show)) {
        return false;
      }
      setAttribute(cell!, "data-odr-formula", state.formula);
      setAttribute(cell!, "data-odr-reads", state.reads);
      if (result === undefined) {
        computed.delete(cell!);
      } else {
        computed.set(cell!, result);
      }
      return true;
    };

    if (!apply(formula, shown, undefined)) {
      return null;
    }
    const op = noted(
      {
        op: "setCell",
        sheet: this.sheet.index,
        column,
        row,
        from: fromValue(before, formulaBefore),
        value,
      },
      // `setCell` states no boolean and no error
      formulaBefore.formula !== null || shownBefore.type === before.type,
    );
    if (formula.formula !== null) {
      this.log.written.set(op, { cell, reads: formula.reads });
    }
    return {
      op,
      undo: () => {
        apply(formulaBefore, shownBefore, computedBefore);
        if (made) {
          this.sheet.api.unmaterialize(made);
        }
      },
      redo: () => {
        if (made) {
          this.sheet.api.rematerialize(made);
        }
        apply(formula, shown, undefined);
      },
    };
  }

  /// Empties @p cells as one step. A lock on one refuses them all.
  clear(cells: SelectedCell[]) {
    const refused = cells.some((at) => this.refuseAt(at.column, at.row));
    const steps: Step[] = [];
    this.sheet.api.together(() => {
      (refused ? [] : cells).forEach((at) => {
        const step = this.change(at.column, at.row, { type: "empty" });
        if (step !== null) {
          steps.push(step);
        }
      });
    });
    if (steps.length > 0) {
      this.log.addSteps(steps);
    }
  }

  /// Applies another participant's `setCell` @p op; false where it cannot.
  apply(op: Op) {
    if (op.value.type === "formula" && this.formulas.ready() === null) {
      return false;
    }
    const api = this.sheet.api;
    let made = null;
    if (api.cellAt(op.column, op.row) === null) {
      made = api.materialize(op.column, op.row);
      if (made === null) {
        return false;
      }
    }
    if (this.write(op.column, op.row, op.value, made)) {
      return true;
    }
    // nothing written is right only where the cell holds the value already
    const held =
      api.cellAt(op.column, op.row) !== null &&
      this.holds(op.column, op.row, op.value);
    if (made !== null) {
      api.unmaterialize(made);
    }
    return held;
  }
}
