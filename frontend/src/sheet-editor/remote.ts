// The edits of another participant, and the page's own ones taken back by the
// session.

import type { Op } from "../odr.ts";
import { isStrokeOp } from "./ops.ts";
import { Part } from "../lifecycle.ts";
import type { SheetEditing } from "./sheet-editing.ts";

export class Remote extends Part<SheetEditing> {
  /// Suspends the open editor for @p ops, null for ones that are not known.
  /// The function it answers resumes it past the ops that ran.
  private suspendAll(ops: Op[] | null) {
    const moves =
      ops === null || ops.some((op) => /(Rows|Columns|Sheet)$/.test(op.op));
    const resumes = this.owner.editors.all.map((editor) =>
      editor.suspend(moves),
    );
    return function (ran: Op[] | null) {
      resumes.forEach((resume) => {
        resume(ran);
      });
    };
  }

  /// Applies another participant's @p ops, whole or not at all. The page's
  /// own undo history ends there.
  readonly applyRemote = (ops: Op[]) => {
    const resume = this.suspendAll(ops);
    const start = this.owner.history.entries.length;
    let applied = true;
    this.owner.history.remote = true;
    try {
      for (let i = 0; i < ops.length && applied; ++i) {
        if (/Sheet$/.test(ops[i].op)) {
          applied = this.owner.sheets.runSheetOp(ops[i]) !== null;
          continue;
        }
        if (isStrokeOp(ops[i])) {
          applied = this.owner.strokes.applyStrokeOp(ops[i]);
          continue;
        }
        const editor = this.owner.editors.editorOf(ops[i].sheet);
        applied = editor !== null && editor.apply(ops[i]);
      }
    } catch (error) {
      applied = false;
    }
    if (!applied) {
      while (this.owner.history.entries.length > start) {
        this.owner.history.entries.pop()!.undo();
      }
    }
    this.owner.history.remote = false;
    if (applied) {
      this.owner.history.floor = this.owner.history.entries.length;
      this.owner.history.undone = [];
    }
    this.owner.editors.repaintAll();
    this.parts.editing.changed();
    resume(applied ? ops : []);
    return applied;
  };

  /// Takes back the page's own @p transactions; false where it cannot.
  readonly rollback = (transactions: number[]) => {
    const ops = this.owner.history.sent.inverses(transactions);
    const resume = this.suspendAll(ops);
    const taken = this.owner.history.sent.rollback(transactions);
    this.owner.editors.repaintAll();
    this.parts.editing.changed();
    resume(ops);
    return taken;
  };
}
