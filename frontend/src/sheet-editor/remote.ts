// The edits of another participant, and the page's own ones taken back by the
// session.

import { odr } from "../odr.ts";
import type { Op } from "../odr.ts";
import { editorOf, editors, repaintAll } from "./editors.ts";
import { isStrokeOp } from "./ops.ts";
import { shared } from "./shared.ts";
import { runSheetOp } from "./sheets.ts";
import { applyStrokeOp } from "./strokes.ts";

/// Suspends the open editor for @p ops, null for ones that are not known.
/// The function it answers resumes it past the ops that ran.
function suspendAll(ops: Op[] | null) {
  const moves =
    ops === null || ops.some((op) => /(Rows|Columns|Sheet)$/.test(op.op));
  const resumes = editors.map((editor) => editor.suspend(moves));
  return function (ran: Op[] | null) {
    resumes.forEach((resume) => {
      resume(ran);
    });
  };
}

/// Applies another participant's @p ops, whole or not at all. The page's
/// own undo history ends there.
export function applyRemote(ops: Op[]) {
  const resume = suspendAll(ops);
  const start = shared.history.length;
  let applied = true;
  shared.remote = true;
  try {
    for (let i = 0; i < ops.length && applied; ++i) {
      if (/Sheet$/.test(ops[i].op)) {
        applied = runSheetOp(ops[i]) !== null;
        continue;
      }
      if (isStrokeOp(ops[i])) {
        applied = applyStrokeOp(ops[i]);
        continue;
      }
      const editor = editorOf(ops[i].sheet);
      applied = editor !== null && editor.apply(ops[i]);
    }
  } catch (error) {
    applied = false;
  }
  if (!applied) {
    while (shared.history.length > start) {
      shared.history.pop()!.undo();
    }
  }
  shared.remote = false;
  if (applied) {
    shared.floor = shared.history.length;
    shared.undone = [];
  }
  repaintAll();
  odr.editing.changed();
  resume(applied ? ops : []);
  return applied;
}

/// Takes back the page's own @p transactions; false where it cannot.
export function rollback(transactions: number[]) {
  const ops = shared.sent.inverses(transactions);
  const resume = suspendAll(ops);
  const taken = shared.sent.rollback(transactions);
  repaintAll();
  odr.editing.changed();
  resume(ops);
  return taken;
}
