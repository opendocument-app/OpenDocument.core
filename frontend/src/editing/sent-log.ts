// What was sent to the session, and how it is taken back.

import type { Op, SentLog } from "../odr.ts";

interface SentEntry {
  transaction: number;
  takeBack: (() => void) | null;
  inverse: Op[] | null;
  ops: Op[];
}

/// The ops that take @p ops back, last first; null where @p invert answers
/// null for one.
export function inverseOf(ops: Op[], invert: (op: Op) => Op | null) {
  const inverse: Op[] = [];
  for (let i = ops.length - 1; i >= 0; --i) {
    const op = invert(ops[i]);
    if (op === null) {
      return null;
    }
    inverse.push(op);
  }
  return inverse;
}

/// What an editor sent and the session has not answered yet, oldest first,
/// each with how to take it back should the session refuse it: `takeBack`
/// puts the page back, until another participant's edit lands after it; then
/// `inverse`, the ops that take it back, rewritten past that edit, null where
/// one has none. @p invert answers the op that takes one back, or null;
/// @p apply runs ops on the page and answers whether it could; @p takenBack
/// hears of the ops a rollback took back.
export function sentLog(
  invert: (op: Op) => Op | null,
  apply: (ops: Op[]) => boolean,
  takenBack: (inverse: Op[]) => void,
): SentLog {
  let sent: SentEntry[] = [];
  return {
    clear() {
      sent = [];
    },
    /// Nothing where @p transaction is null: the page is not connected.
    remember(transaction, ops, takeBack) {
      if (transaction === null) {
        return;
      }
      sent.push({
        transaction,
        takeBack,
        inverse: inverseOf(ops, invert),
        ops,
      });
    },
    /// Whether an unanswered transaction puts in the element @p id.
    inserted(id) {
      return sent.some((entry) =>
        entry.ops.some(
          (op) => /^insert(?!Text$)/.test(op.op) && String(op.id) === id,
        ),
      );
    },
    acknowledged(transaction) {
      sent = sent.filter((entry) => entry.transaction > transaction);
    },
    /// One take-back for what @p event's transaction sent, its inverse
    /// rewritten past the ops another participant's edit ran as after it.
    rebase(event) {
      let ops: Op[] = [];
      let inverse: Op[] | null = [];
      let at = -1;
      for (let i = sent.length - 1; i >= 0; --i) {
        if (sent[i].transaction === event.transaction) {
          inverse =
            inverse === null || sent[i].inverse === null
              ? null
              : inverse.concat(sent[i].inverse!);
          ops = sent[i].ops.concat(ops);
          sent.splice(i, 1);
          at = i;
        }
      }
      if (at === -1) {
        return;
      }
      if (inverse !== null) {
        const moved = event.transform(inverse, event.ops, true);
        inverse = moved === null || moved.conflict ? null : moved.ops!;
      }
      sent.splice(at, 0, {
        transaction: event.transaction,
        takeBack: null,
        inverse,
        ops,
      });
    },
    /// The ops `rollback` of @p transactions runs, null where one has none.
    inverses(transactions) {
      return sent.reduceRight<Op[] | null>(
        (ops, entry) =>
          transactions.indexOf(entry.transaction) === -1
            ? ops
            : ops === null || entry.inverse === null
              ? null
              : ops.concat(entry.inverse),
        [],
      );
    },
    /// Takes back what the refused @p transactions sent, newest first. False
    /// where one has no inverse past another participant's edit.
    rollback(transactions) {
      let taken = true;
      for (let i = sent.length - 1; i >= 0; --i) {
        const entry = sent[i];
        if (transactions.indexOf(entry.transaction) !== -1) {
          sent.splice(i, 1);
          if (entry.takeBack !== null) {
            entry.takeBack();
          } else if (entry.inverse === null || !apply(entry.inverse)) {
            taken = false;
          }
          if (entry.inverse !== null) {
            takenBack(entry.inverse);
          }
        }
      }
      return taken;
    },
  };
}
