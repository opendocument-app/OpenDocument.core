// The session while one is connected, and the transactions on their way to it. See
// `docs/design/collaborative-editing.md` decision 3.

import type { Op, Transform } from "../../odr.ts";
import type { EditHost, RemotePresenceMessage } from "../../../page-api";
import type { MovePosition } from "./selection.ts";
import { Part } from "../../lifecycle.ts";
import type { Editing } from "../editing.ts";

interface Transaction {
  id: number;
  ops: Op[];
}

interface HistoryEntry {
  revision: number;
  ops: Op[];
}

interface Session {
  submit: NonNullable<EditHost["submit"]>;
  client: number;
  revision: number;
  next: number;
  outgoing: Transaction | null;
  inFlight: Transaction | null;
  queue: Transaction[];
  transform: Transform | null;
  refused: number[];
  movePosition: MovePosition | null;
  history: HistoryEntry[];
  historyFrom: number;
  presence: string;
  presenceSeq: number;
  presenceSeen: Map<number, number>;
  ahead: Map<number, RemotePresenceMessage>;
}

const later =
  typeof queueMicrotask === "function"
    ? queueMicrotask
    : (task: () => void) => {
        Promise.resolve().then(task);
      };

// as many of the session's last transactions as a late presence update
// may have to be moved past
const HISTORY = 200;

export class Outbox extends Part<Editing> {
  /// The host this page streams its transactions to, while one is connected:
  /// the one transaction it waits on, the ones queued behind it and the one
  /// the running task gathers.
  session: Session | null = null;

  send() {
    const session = this.session!;
    if (session.inFlight !== null || session.queue.length === 0) {
      return;
    }
    const transaction = session.queue.shift()!;
    session.inFlight = transaction;
    session.submit({
      type: "transaction",
      client: session.client,
      id: transaction.id,
      base: session.revision,
      version: 3,
      ops: transaction.ops,
    });
  }

  /// The transactions the page has not had answered, oldest first.
  unanswered(): Transaction[] {
    const session = this.session!;
    return (session.inFlight === null ? [] : [session.inFlight]).concat(
      session.queue,
    );
  }

  /// Ends the transaction the running task gathered: a gesture's steps are
  /// recorded in one task, and travel, apply and fail together.
  readonly flush = () => {
    if (this.session === null || this.session.outgoing === null) {
      return;
    }
    this.session.queue.push(this.session.outgoing);
    this.session.outgoing = null;
    this.send();
  };

  /// Puts @p ops into the transaction the running task gathers, and answers its
  /// id.
  gather(ops: Op[]) {
    const session = this.session!;
    if (session.outgoing === null) {
      session.outgoing = { id: session.next++, ops: [] };
      later(this.flush);
    }
    for (const op of ops) {
      session.outgoing.ops.push(op);
    }
    return session.outgoing.id;
  }

  /// The ops the page applied after revision @p base, in order: what the
  /// session ordered since, then what it has not answered. Null where the
  /// page no longer knows.
  appliedSince(base: number) {
    const session = this.session!;
    if (base < session.historyFrom) {
      return null;
    }
    let ops: Op[] = [];
    for (const known of session.history) {
      if (known.revision > base) {
        ops = ops.concat(known.ops);
      }
    }
    this.unanswered().forEach((transaction) => {
      ops = ops.concat(transaction.ops);
    });
    if (session.outgoing !== null) {
      ops = ops.concat(session.outgoing.ops);
    }
    return ops;
  }

  remember(revision: number, ops: Op[]) {
    const session = this.session!;
    session.history.push({ revision, ops });
    if (session.history.length > HISTORY) {
      session.historyFrom = session.history.shift()!.revision;
    }
  }
}
