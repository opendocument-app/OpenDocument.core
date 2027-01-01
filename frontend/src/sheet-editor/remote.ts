// The edits of another participant, and the page's own ones taken back by the
// session.

import type { Op } from "../odr.ts";
import { isStrokeOp } from "./ops.ts";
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
    if (!applied) {
      while (this.history.entries.length > start) {
        this.history.entries.pop()!.undo();
      }
    }
    this.history.applyingRemote = false;
    if (applied) {
      this.history.floor = this.history.entries.length;
      this.history.undone = [];
    }
    this.owner.editors.repaintAll();
    this.parts.editing.changed();
    resume(applied ? ops : []);
    return applied;
  };

  /// Takes back the page's own @p transactions; false where it cannot.
  readonly rollback = (transactions: number[]) => {
    const ops = this.history.sent.inverses(transactions);
    const resume = this.suspendAll(ops);
    const taken = this.history.sent.rollback(transactions);
    this.owner.editors.repaintAll();
    this.parts.editing.changed();
    resume(ops);
    return taken;
  };
}
