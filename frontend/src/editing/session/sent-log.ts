// What was sent to the session, and how it is taken back.

import type { Op, SentLog } from "../../odr.ts";

interface SentEntry {
  transaction: number;
  takeBack: (() => void) | null;
  ops: Op[];
  /// Whether every op has an inverse, which a rewritten one does not tell.
  invertible: boolean;
}

function opsOf(entries: SentEntry[]) {
  return entries.reduce<Op[]>((ops, entry) => ops.concat(entry.ops), []);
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
/// the inverse of `ops`, which are rewritten past that edit. @p invert answers
/// the op that takes one back, or null; @p apply runs ops on the page and
/// answers whether it could; @p takenBack hears of the ops a rollback took
/// back, @p rewritten of ops and what they became.
export function sentLog(
  invert: (op: Op) => Op | null,
  apply: (ops: Op[]) => boolean,
  takenBack: (inverse: Op[]) => void,
  rewritten: (before: Op[], now: Op[]) => void = () => {},
): SentLog {
  let sent: SentEntry[] = [];
  const inverseNow = (entry: SentEntry) =>
    entry.invertible ? inverseOf(entry.ops, invert) : null;
  /// Takes @p ops back one by one, as an inverse may depend on what the page
  /// shows then. Answers what it ran.
  const undoOps = (ops: Op[]) => {
    const ran: Op[] = [];
    for (let i = ops.length - 1; i >= 0; --i) {
      const op = invert(ops[i]);
      if (op === null || !apply([op])) {
        break;
      }
      ran.push(op);
    }
    return ran;
  };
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
        ops,
        invertible: inverseOf(ops, invert) !== null,
      });
    },
    unanswered() {
      return opsOf(sent);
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
    /// One take-back for what @p event's transaction sent: the inverse of its
    /// ops as rewritten, as some of them may do nothing any more.
    rebase(event) {
      const transaction = event.transaction;
      const at = sent.findIndex((entry) => entry.transaction === transaction);
      if (at === -1) {
        return;
      }
      const invertible = sent.every(
        (entry) => entry.transaction !== transaction || entry.invertible,
      );
      rewritten(
        opsOf(sent.filter((entry) => entry.transaction === transaction)),
        event.ops,
      );
      sent = sent.filter((entry) => entry.transaction !== transaction);
      sent.splice(at, 0, {
        transaction,
        takeBack: null,
        ops: event.ops,
        invertible,
      });
    },
    /// The ops `rollback` of @p transactions runs, null where one has none.
    inverses(transactions) {
      return sent.reduceRight<Op[] | null>((ops, entry) => {
        if (ops === null || !transactions.includes(entry.transaction)) {
          return ops;
        }
        const inverse = inverseNow(entry);
        return inverse === null ? null : ops.concat(inverse);
      }, []);
    },
    /// Forgets @p transaction, and answers the ops that take it back once they
    /// were rewritten past the ones after it. Null, and nothing, where it did
    /// more than change texts, styles and values: what puts elements back or
    /// joins them does not say where among later ones they go.
    drop(transaction) {
      const inverse = this.inverses([transaction]);
      if (
        inverse === null ||
        !inverse.every((op) => /^(insertText|deleteText|set.+)$/.test(op.op))
      ) {
        return null;
      }
      sent = sent.filter((entry) => entry.transaction !== transaction);
      return inverse;
    },
    /// Takes back what the refused @p transactions sent, newest first. False
    /// where one has no inverse past another participant's edit.
    rollback(transactions) {
      let taken = true;
      for (let i = sent.length - 1; i >= 0; --i) {
        const entry = sent[i];
        if (transactions.includes(entry.transaction)) {
          sent.splice(i, 1);
          let inverse: Op[] | null;
          if (entry.takeBack !== null) {
            inverse = inverseNow(entry);
            entry.takeBack();
          } else {
            inverse = entry.invertible ? undoOps(entry.ops) : [];
            taken =
              taken && entry.invertible && inverse.length === entry.ops.length;
          }
          if (inverse !== null) {
            takenBack(inverse);
          }
        }
      }
      return taken;
    },
  };
}
