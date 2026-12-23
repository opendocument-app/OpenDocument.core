// The log of one sheet: its steps on the history all sheets share.

import { odr } from "../odr.ts";
import type { Op } from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import { repaintAll } from "./editors.ts";
import { coalesced } from "./ops.ts";
import type { WrittenFormula } from "./readers.ts";
import { record, shared } from "./shared.ts";

/// A change already on the page.
export interface Step {
  op: Op;
  undo(): void;
  redo(): void;
}

/// @p op, noted as partial unless its `from` is the @p whole of what it
/// replaced.
export function noted(op: Op, whole: boolean) {
  if (!whole) {
    shared.partial.add(op);
  }
  return op;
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

  /// This sheet's operations and the other sheets' reference moves, folded.
  coalesced() {
    return coalesced(shared.history, this.sheet.table, this.written);
  }

  /// Joins what is already on the page to the log as one entry.
  add(ops: Op[], undo: () => void, redo: () => void) {
    record({
      sheet: this.sheet.index,
      table: this.sheet.table,
      replay: this.replay,
      ops,
      undo,
      redo,
    });
  }

  /// As `add`, for ops a formula may read or move with.
  addOps(ops: Op[], undo: () => void, redo: () => void) {
    this.add(ops, undo, redo);
    repaintAll();
    odr.editing.changed();
  }

  /// Joins @p steps, already on the page, to the log as one.
  addSteps(steps: Step[]) {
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
    );
  }
}
