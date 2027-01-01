// The log of one sheet: its steps on the history all sheets share.

import type { MadeCells, Op } from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import { coalesced } from "./ops.ts";
import type { WrittenFormula } from "./formula-cells.ts";

/// A change already on the page.
export interface Step {
  op: Op;
  undo(): void;
  redo(): void;
}

export class SheetLog {
  /// By the `setCell` op that wrote the formula.
  readonly written = new WeakMap<Op, WrittenFormula>();
  private readonly sheet: EditedSheet;
  private readonly replay: (move: () => void) => void;

  /// @p replay runs an undo or a redo of a step here.
  constructor(sheet: EditedSheet, replay: (move: () => void) => void) {
    this.sheet = sheet;
    this.replay = replay;
  }

  /// @p op, noted as partial unless its `from` is the @p whole of what it
  /// replaced.
  noted(op: Op, whole: boolean) {
    if (!whole) {
      this.sheet.page.history.partial.add(op);
    }
    return op;
  }

  /// This sheet's operations and the other sheets' reference moves, folded.
  coalesced() {
    return coalesced(
      this.sheet.page.history.entries,
      this.sheet.element,
      this.written,
    );
  }

  /// Joins what is already on the page to the log as one entry. The rows and
  /// columns @p made for it go with its undo.
  add(
    ops: Op[],
    undo: () => void,
    redo: () => void,
    made: MadeCells | null = null,
  ) {
    const api = this.sheet.api;
    this.sheet.page.history.record({
      sheet: this.sheet.index,
      element: this.sheet.element,
      replay: this.replay,
      ops,
      undo: () => {
        undo();
        if (made !== null) {
          api.unmaterialize(made);
        }
      },
      redo: () => {
        if (made !== null) {
          api.rematerialize(made);
        }
        redo();
      },
    });
  }

  /// As `add`, for ops a formula may read or move with.
  addOps(
    ops: Op[],
    undo: () => void,
    redo: () => void,
    made?: MadeCells | null,
  ) {
    this.add(ops, undo, redo, made);
    this.sheet.page.editors.repaintAll();
    this.sheet.editing.changed();
  }

  /// Joins @p steps, already on the page, to the log as one.
  addSteps(steps: Step[], made?: MadeCells | null) {
    this.addOps(
      steps.map((step) => step.op),
      () => {
        this.sheet.api.together(() => {
          steps
            .slice()
            .reverse()
            .forEach((step) => {
              step.undo();
            });
        });
      },
      () => {
        this.sheet.api.together(() => {
          steps.forEach((step) => {
            step.redo();
          });
        });
      },
      made,
    );
  }
}
