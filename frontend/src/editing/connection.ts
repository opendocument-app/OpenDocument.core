// The connection to a session, and the transactions on their way to it. See
// `docs/design/collaborative-editing.md` decision 3.

import type { Op, Transform } from "../odr.ts";
import type { EditHost, RemotePresenceMessage } from "../../page-api";
import type { MovePosition } from "./selection.ts";
import { Part } from "../lifecycle.ts";
import type { EditingMode } from "./editing.ts";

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
    : function (task: () => void) {
        Promise.resolve().then(task);
      };

// as many of the session's last transactions as a late presence update
// may have to be moved past
const HISTORY = 200;

export class Connection extends Part<EditingMode> {
  /// The host this page streams its transactions to, while one is connected:
  /// the one transaction it waits on, the ones queued behind it and the one
  /// the running task gathers.
  session: Session | null = null;

  setSession(next: Session | null) {
    this.session = next;
  }

  send() {
    if (this.session!.inFlight !== null || this.session!.queue.length === 0) {
      return;
    }
    const transaction = this.session!.queue.shift()!;
    this.session!.inFlight = transaction;
    this.session!.submit({
      type: "transaction",
      client: this.session!.client,
      id: transaction.id,
      base: this.session!.revision,
      version: 3,
      ops: transaction.ops,
    });
  }

  /// The transactions the page has not had answered, oldest first.
  unanswered(): Transaction[] {
    return (
      this.session!.inFlight === null ? [] : [this.session!.inFlight]
    ).concat(this.session!.queue);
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
    if (this.session!.outgoing === null) {
      this.session!.outgoing = { id: this.session!.next++, ops: [] };
      later(this.flush);
    }
    for (let i = 0; i < ops.length; ++i) {
      this.session!.outgoing.ops.push(ops[i]);
    }
    return this.session!.outgoing.id;
  }

  /// The ops the page applied after revision @p base, in order: what the
  /// session ordered since, then what it has not answered. Null where the
  /// page no longer knows.
  appliedSince(base: number) {
    const history = this.session!.history;
    if (base < this.session!.historyFrom) {
      return null;
    }
    let ops: Op[] = [];
    for (let i = 0; i < history.length; ++i) {
      if (history[i].revision > base) {
        ops = ops.concat(history[i].ops);
      }
    }
    this.unanswered().forEach((transaction) => {
      ops = ops.concat(transaction.ops);
    });
    if (this.session!.outgoing !== null) {
      ops = ops.concat(this.session!.outgoing.ops);
    }
    return ops;
  }

  remember(revision: number, ops: Op[]) {
    this.session!.history.push({ revision, ops });
    if (this.session!.history.length > HISTORY) {
      this.session!.historyFrom = this.session!.history.shift()!.revision;
    }
  }
}
