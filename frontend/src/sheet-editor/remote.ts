// The edits of another participant, and the page's own ones taken back by the
// session.

import type { Op } from "../odr.ts";
import { isStrokeOp, STRUCTURE_OPS } from "./ops.ts";
import { Part } from "../lifecycle.ts";
import type { WorkbookEditor } from "./workbook-editor.ts";

export class Remote extends Part<WorkbookEditor> {
  private get history() {
    return this.owner.history;
  }

  /// Suspends the open editor for @p ops, null for ones that are not known.
  /// The function it answers resumes it past the ops that ran.
  private suspendAll(ops: Op[] | null) {
    const moves =
      ops === null || ops.some((op) => /(Rows|Columns|Sheet)$/.test(op.op));
    const resumes = this.owner.editors.all.map((editor) =>
      editor.overlay.suspend(moves),
    );
    return (ran: Op[] | null) => {
      resumes.forEach((resume) => {
        resume(ran);
      });
    };
  }

  /// Applies another participant's @p ops, whole or not at all. The page's
  /// own undo history ends there.
  readonly applyRemote = (ops: Op[]) => {
    const resume = this.suspendAll(ops);
    const start = this.history.entries.length;
    let applied = true;
    this.history.applyingRemote = true;
    try {
      for (let i = 0; i < ops.length && applied; ++i) {
        if (ops[i].op.endsWith("Sheet")) {
          applied = this.owner.sheetOps.runSheetOp(ops[i]) !== null;
          continue;
        }
        if (isStrokeOp(ops[i])) {
          applied = this.owner.strokes.applyStrokeOp(ops[i]);
          continue;
        }
        const editor = this.owner.editors.editorOf(ops[i].sheet);
        applied = editor?.applyRemote(ops[i]) ?? false;
      }
    } catch {
      applied = false;
    }
    const made = this.history.entries.slice(start);
    const takeBack = () => {
      for (const entry of made.reverse()) {
        entry.undo();
        // a save since left it off the history
        const entries = this.history.entries;
        if (entries[entries.length - 1] === entry) {
          entries.pop();
        }
      }
    };
    if (!applied) {
      takeBack();
    }
    this.history.applyingRemote = false;
    if (applied) {
      this.history.sent.applied(takeBack);
      this.history.floor = this.history.entries.length;
      this.history.undone = [];
    }
    this.owner.editors.repaintAll();
    this.parts.editing.changed();
    resume(applied ? ops : []);
    return applied;
  };

  /// What a formula refers to after two edits of rows or columns depends on
  /// which came first.
  readonly needsOrder = (remote: Op[]) => {
    const moves = (op: Op) => STRUCTURE_OPS[op.op] !== undefined;
    return remote.some(moves) && this.history.sent.unanswered().some(moves);
  };

  readonly reorder = (moved: Op[]) =>
    this.rewinding(moved, () => this.history.sent.reorder());

  /// Runs @p change, which takes edits back and others again; in all it does
  /// @p ops, null for what has none.
  private rewinding<T>(ops: Op[] | null, change: () => T) {
    const resume = this.suspendAll(ops);
    const result = change();
    this.owner.editors.repaintAll();
    this.parts.editing.changed();
    resume(ops);
    return result;
  }

  /// Takes back the page's own transactions from @p first on; false where it
  /// cannot.
  readonly rollback = (first: number) => {
    const sent = this.history.sent;
    return this.rewinding(sent.inverses(first), () => sent.rollback(first));
  };
}
