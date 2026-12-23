// The connection to a session, and the transactions on their way to it. See
// `docs/design/collaborative-editing.md` decision 3.

import type { Op, Transform } from "../odr.ts";
import type { EditHost, RemotePresenceMessage } from "../../page-api";
import type { MovePosition } from "./selection.ts";

interface Transaction {
  id: number;
  ops: Op[];
}

interface HistoryEntry {
  revision: number;
  ops: Op[];
}

interface Connection {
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

/// The host this page streams its transactions to, while one is connected:
/// the one transaction it waits on, the ones queued behind it and the one
/// the running task gathers.
export let connection: Connection | null = null;

export function setConnection(next: Connection | null) {
  connection = next;
}

export function send() {
  if (connection!.inFlight !== null || connection!.queue.length === 0) {
    return;
  }
  const transaction = connection!.queue.shift()!;
  connection!.inFlight = transaction;
  connection!.submit({
    type: "transaction",
    client: connection!.client,
    id: transaction.id,
    base: connection!.revision,
    version: 3,
    ops: transaction.ops,
  });
}

/// The transactions the page has not had answered, oldest first.
export function unanswered(): Transaction[] {
  return (connection!.inFlight === null ? [] : [connection!.inFlight]).concat(
    connection!.queue,
  );
}

/// Ends the transaction the running task gathered: a gesture's steps are
/// recorded in one task, and travel, apply and fail together.
export function flush() {
  if (connection === null || connection.outgoing === null) {
    return;
  }
  connection.queue.push(connection.outgoing);
  connection.outgoing = null;
  send();
}

const later =
  typeof queueMicrotask === "function"
    ? queueMicrotask
    : function (task: () => void) {
        Promise.resolve().then(task);
      };

/// Puts @p ops into the transaction the running task gathers, and answers its
/// id.
export function gather(ops: Op[]) {
  if (connection!.outgoing === null) {
    connection!.outgoing = { id: connection!.next++, ops: [] };
    later(flush);
  }
  for (let i = 0; i < ops.length; ++i) {
    connection!.outgoing.ops.push(ops[i]);
  }
  return connection!.outgoing.id;
}

// as many of the session's last transactions as a late presence update
// may have to be moved past
const HISTORY = 200;

/// The ops the page applied after revision @p base, in order: what the
/// session ordered since, then what it has not answered. Null where the
/// page no longer knows.
export function appliedSince(base: number) {
  const history = connection!.history;
  if (base < connection!.historyFrom) {
    return null;
  }
  let ops: Op[] = [];
  for (let i = 0; i < history.length; ++i) {
    if (history[i].revision > base) {
      ops = ops.concat(history[i].ops);
    }
  }
  unanswered().forEach((transaction) => {
    ops = ops.concat(transaction.ops);
  });
  if (connection!.outgoing !== null) {
    ops = ops.concat(connection!.outgoing.ops);
  }
  return ops;
}

export function remember(revision: number, ops: Op[]) {
  connection!.history.push({ revision, ops });
  if (connection!.history.length > HISTORY) {
    connection!.historyFrom = connection!.history.shift()!.revision;
  }
}
