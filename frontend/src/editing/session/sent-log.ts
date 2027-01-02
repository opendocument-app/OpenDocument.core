// What was sent to the session, and how it is taken back.

import type { Op, SentLog } from "../../odr.ts";

/// A transaction the session has not answered yet.
interface Pending {
  transaction: number;
  /// Rewritten past each edit of another participant that lands after it.
  ops: Op[];
  /// Whether every op has an inverse, which a rewritten one does not tell.
  invertible: boolean;
  /// What landed after it, as it runs on the page without this transaction and
  /// the ones after it.
  since: Op[][];
}

/// A change of the page, by a transaction or, where that is null, by another
/// participant.
interface Change {
  transaction: number | null;
  takeBack(): void;
}

function opsOf(entries: Pending[]) {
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

/// What an editor sent and the session has not answered yet, oldest first. A
/// refused transaction is taken back exactly: the page goes back to where it
/// was ahead of it, and takes again what the others did since. @p invert answers
/// the op that takes one back, or null; @p apply runs another participant's ops
/// on the page and answers whether it could; @p takenBack hears of the ops a
/// rollback took back, @p rewritten of ops and what they became.
export function sentLog(
  invert: (op: Op) => Op | null,
  apply: (ops: Op[]) => boolean,
  takenBack: (inverse: Op[]) => void,
  rewritten: (before: Op[], now: Op[]) => void = () => {},
): SentLog {
  let sent: Pending[] = [];
  /// What the page did from the first of `sent` on.
  let changes: Change[] = [];
  const find = (transaction: number) =>
    sent.find((entry) => entry.transaction === transaction);
  const from = (first: number) =>
    sent.filter((entry) => entry.transaction >= first);
  const inverseOfAll = (entries: Pending[]) =>
    entries.every((entry) => entry.invertible)
      ? inverseOf(opsOf(entries), invert)
      : null;
  /// Takes back `changes` from @p at on, last first.
  const rewind = (at: number) => {
    const gone = changes.splice(at);
    gone.reverse().forEach((change) => {
      change.takeBack();
    });
  };
  const forgetAnswered = () => {
    const first = changes.findIndex(
      (change) => change.transaction === sent[0]?.transaction,
    );
    changes = sent.length === 0 ? [] : changes.slice(first);
  };
  return {
    clear() {
      sent = [];
      changes = [];
    },
    /// Nothing where @p transaction is null: the page is not connected.
    remember(transaction, ops, takeBack) {
      if (transaction === null) {
        return;
      }
      changes.push({ transaction, takeBack });
      const invertible = inverseOf(ops, invert) !== null;
      const entry = find(transaction);
      if (entry === undefined) {
        sent.push({ transaction, ops: ops.slice(), invertible, since: [] });
      } else {
        entry.ops.push(...ops);
        entry.invertible &&= invertible;
      }
    },
    /// Notes that the page applied another participant's ops, which
    /// @p takeBack takes back.
    applied(takeBack) {
      if (sent.length > 0) {
        changes.push({ transaction: null, takeBack });
      }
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
      forgetAnswered();
    },
    rebase(event) {
      const entry = find(event.transaction);
      if (entry === undefined) {
        return;
      }
      rewritten(entry.ops, event.ops);
      entry.ops = event.ops;
      entry.since.push(event.remote);
    },
    /// The ops that take back the transactions from @p first on, null where one
    /// has none.
    inverses(first) {
      return inverseOfAll(from(first));
    },
    /// Forgets @p transaction, and answers the ops that take it back once they
    /// were rewritten past the ones after it. Null, and nothing, where it did
    /// more than change texts, styles and values: what puts elements back or
    /// joins them does not say where among later ones they go, and a paragraph
    /// may not find back into its list.
    drop(transaction) {
      const inverse = inverseOfAll(
        sent.filter((entry) => entry.transaction === transaction),
      );
      if (
        inverse === null ||
        !inverse.every((op) =>
          /^(insertText|deleteText|set(?!ParagraphList|List).+)$/.test(op.op),
        )
      ) {
        return null;
      }
      sent = sent.filter((entry) => entry.transaction !== transaction);
      forgetAnswered();
      return inverse;
    },
    /// Puts the page into the order of the session: what the others did, which
    /// `rebase` was told of, ahead of every unanswered transaction.
    reorder() {
      const since = sent[0].since;
      rewind(0);
      if (!since.every(apply)) {
        return { taken: false, lost: null };
      }
      changes = [];
      const lost = sent.find((entry) => {
        entry.since = [];
        const at = changes.length;
        const taken = apply(entry.ops);
        changes.slice(at).forEach((change) => {
          change.transaction = entry.transaction;
        });
        return !taken;
      });
      if (lost === undefined) {
        return { taken: true, lost: null };
      }
      sent = sent.slice(0, sent.indexOf(lost));
      return { taken: true, lost: lost.transaction };
    },
    /// Takes back the unanswered transactions from @p first on. False where the
    /// page cannot take again what the others did since.
    rollback(first) {
      const entry = find(first);
      if (entry === undefined) {
        return true;
      }
      const inverse = this.inverses(first);
      sent = sent.filter((each) => each.transaction < first);
      rewind(changes.findIndex((change) => change.transaction === first));
      const taken = entry.since.every(apply);
      if (inverse !== null) {
        takenBack(inverse);
      }
      return taken;
    },
  };
}
