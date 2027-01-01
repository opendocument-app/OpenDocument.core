// Writing a value or a formula into a cell, and the locks that refuse one.

import { setOrRemove } from "../dom.ts";
import type { EditRefusedReason } from "../../page-api";
import type { CellValue, MadeCells, Op, SelectedCell } from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import type { Formulas } from "./formulas.ts";
import type { SheetLog, Step } from "./log.ts";
import { same } from "./typed-input.ts";

/// What `setCell` writes into a cell.
export type WrittenValue = CellValue | { type: "formula"; formula: string };

/// What a formula cell states, both null for another cell.
interface StatedFormula {
  formula: string | null;
  reads: string | null;
}

/// What a cell held as an op's `from`: its formula where it states one,
/// else its value as `setCell` spells one.
function fromValue(before: CellValue, formula: StatedFormula): WrittenValue {
  if (formula.formula !== null) {
    return { type: "formula", formula: formula.formula };
  }
  switch (before.type) {
    case "empty":
    case "number":
    case "date":
    case "time":
    case "string":
      return before;
    default:
      return { type: "string", text: before.text || "" };
  }
}

/// The formula a cell states, and what it reads, both null for none.
function formulaOf(cell: Element): StatedFormula {
  return {
    formula: cell.getAttribute("data-odr-formula"),
    reads: cell.getAttribute("data-odr-reads"),
  };
}

export class CellWriter {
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
    if (!this.sheet.mode.isEditable()) {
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

  /// Writes @p value at a position as one step, which owns the rows and columns
  /// @p made for the cell. False where that changes nothing.
  write(
    column: number,
    row: number,
    value: WrittenValue,
    made?: MadeCells | null,
  ) {
    const step = this.change(column, row, value);
    if (step !== null) {
      this.log.addSteps([step], made);
    }
    return step !== null;
  }

  /// Shows @p value at a position. The step it is, with the value it replaced
  /// in its op; null where nothing changes. A formula value states its
  /// expression in the syntax of the file, and shows nothing until it is
  /// computed.
  private change(
    column: number,
    row: number,
    value: WrittenValue,
  ): Step | null {
    const cell = this.sheet.api.cellAt(column, row);
    const before = this.sheet.api.valueAt(column, row);
    if (cell === null || before === null || this.holds(column, row, value)) {
      return null;
    }
    // the log replays from the formulas the file states
    this.formulas.formulaCells();
    const formulaBefore = formulaOf(cell);
    const evaluator = this.formulas.evaluator!;
    const formula: StatedFormula =
      value.type === "formula"
        ? {
            formula: value.formula,
            reads: evaluator.reads(
              value.formula,
              evaluator.namesAfter(this.log.coalesced()),
            ),
          }
        : { formula: null, reads: null };
    const shownBefore = this.sheet.api.shownAt(column, row)!;
    const shown: CellValue =
      value.type === "formula" ? { type: "empty" } : value;
    const computed = this.formulas.computed;
    const computedBefore = computed.get(cell);

    // what a repaint computes for the cell, and what an undo puts back
    const apply = (
      state: StatedFormula,
      show: CellValue,
      result: CellValue | undefined,
    ) => {
      if (!this.sheet.api.showValue(column, row, show)) {
        return false;
      }
      setOrRemove(cell, "data-odr-formula", state.formula);
      setOrRemove(cell, "data-odr-reads", state.reads);
      if (result === undefined) {
        computed.delete(cell);
      } else {
        computed.set(cell, result);
      }
      return true;
    };

    if (!apply(formula, shown, undefined)) {
      return null;
    }
    const op = this.log.noted(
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
      },
      redo: () => {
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
  applyRemote(op: Op) {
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
