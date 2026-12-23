// Streaming the page's edits to a session, and taking what it answers and
// what the others did. See `docs/design/collaborative-editing.md` decision 3.

import { odr } from "../odr.ts";
import type { Op } from "../odr.ts";
import type {
  AckMessage,
  EditHost,
  PresenceMessage,
  RefuseMessage,
  RemoteTransactionMessage,
  SessionMessage,
  TransactionMessage,
} from "../../page-api";
import {
  connection,
  flush,
  gather,
  remember,
  send,
  setConnection,
  unanswered,
} from "./connection.ts";
import { ask, changed, editors, operations, tell } from "./editors.ts";
import { codes, fire, messages, refuse } from "./host.ts";
import {
  clearPeers,
  followAuthor,
  movePeers,
  schedulePresence,
  takeAhead,
  takePresence,
} from "./presence.ts";

/// What `rebase` answers: `conflict` is -1 for none.
interface Rebased {
  ops: Op[];
  conflict: number;
  reason?: string | null;
}

/// Rewrites the unanswered transactions to run after @p remote, which the
/// session ordered before them, and answers @p remote rewritten to run
/// after them, with where the first that conflicts sits, -1 for none. The
/// session refuses that one, and the page takes it back with all after it;
/// @p remote then runs after the ones before it.
function rebase(remote: Op[]): Rebased {
  const pending = unanswered();
  for (let i = 0; i < pending.length; ++i) {
    const mine = connection!.transform!(pending[i].ops, remote, true);
    const theirs = connection!.transform!(remote, pending[i].ops, false);
    if (mine === null || theirs === null || mine.conflict || theirs.conflict) {
      const reason =
        (mine && mine.conflict) || (theirs && theirs.conflict) || null;
      return { ops: remote, conflict: i, reason };
    }
    pending[i].ops = mine.ops!;
    remote = theirs.ops!;
    // a transaction's inverse runs where the remote ops past it do
    tell("rebase", {
      transaction: pending[i].id,
      ops: remote,
      transform: connection!.transform!,
    });
  }
  return { ops: remote, conflict: -1 };
}

/// Takes back @p transactions, newest first; false where an editor could
/// not, which ends the connection.
function rollback(transactions: number[]) {
  let taken = true;
  for (let i = 0; i < editors.length; ++i) {
    if (
      typeof editors[i].rollback === "function" &&
      editors[i].rollback!(transactions) === false
    ) {
      taken = false;
    }
  }
  if (!taken) {
    odr.onError!(codes.unnameableEdit || 0, messages.unnameableEdit);
    disconnect();
  }
  return taken;
}

export function connect(host?: EditHost) {
  host = host || {};
  // an editor that streams says so; one that does not would drop every
  // edit, and edits made before connecting never reach the session
  const streams = editors.some(
    (editor) => typeof editor.connect === "function",
  );
  if (!streams || operations().length > 0) {
    return false;
  }
  setConnection({
    submit:
      typeof host.submit === "function"
        ? host.submit
        : function (message: TransactionMessage | PresenceMessage) {
            fire(
              message.type === "presence" ? "onPresence" : "onTransaction",
              message,
            );
          },
    client: typeof host.client === "number" ? host.client : 0,
    revision: typeof host.revision === "number" ? host.revision : 0,
    next: 1,
    outgoing: null,
    inFlight: null,
    queue: [],
    // the module's transform once it loaded; a module from before it
    // has none, and the page then cannot keep edits that cross
    transform: null,
    // the transactions in flight the page took back before the session
    // answered them, whose refusals it waits for
    refused: [],
    // the module's `transformPosition` once it loaded
    movePosition: null,
    // what the session ordered, as `{revision, ops}`, complete after
    // `historyFrom`
    history: [],
    historyFrom: typeof host.revision === "number" ? host.revision : 0,
    // what the host was last told, as JSON: a page with no selection
    // says nothing
    presence: "null",
    // from the clock, so a page that reconnects or reloads under its
    // client id goes on past what the others saw of it
    presenceSeq: Date.now(),
    // includes departures, so a delayed update cannot bring a peer back
    presenceSeen: new Map(),
    ahead: new Map(),
  });
  const connected = connection!;
  const loading = odr.editing.module();
  if (loading !== null) {
    loading.then((instance) => {
      if (typeof instance.transform === "function") {
        connected.transform = function (ops, applied, appliedFirst) {
          return instance.transform(
            JSON.stringify(ops),
            JSON.stringify(applied),
            appliedFirst,
          );
        };
      }
      if (typeof instance.transformPosition === "function") {
        connected.movePosition = function (position, ops, movesWithInsert) {
          return instance.transformPosition(
            JSON.stringify(position),
            JSON.stringify(ops),
            movesWithInsert,
          );
        };
      }
    });
  }
  tell("connect", connected.client);
  schedulePresence();
  return true;
}

/// Goes back to recording only; what is still unanswered stays applied.
export function disconnect() {
  if (connection !== null) {
    setConnection(null);
    clearPeers();
    tell("disconnect");
  }
}

/// Sends @p ops, which the page applied; answers the id of the transaction they
/// travel in, null where nothing is connected.
export function submit(ops: Op[]) {
  if (connection === null || ops.length === 0) {
    return null;
  }
  const id = gather(ops);
  movePeers(ops);
  return id;
}

/// Whether @p id is the transaction the page waits on.
function answers(id: number) {
  return connection!.inFlight !== null && id === connection!.inFlight.id;
}

function takeAck(message: AckMessage) {
  if (connection!.refused.indexOf(message.id) !== -1) {
    // the page and the session disagree on what conflicts
    odr.onError!(codes.EditConflict || 0, messages.EditConflict);
    disconnect();
    return false;
  }
  if (!answers(message.id)) {
    return false;
  }
  remember(message.revision, connection!.inFlight!.ops);
  connection!.revision = message.revision;
  connection!.inFlight = null;
  tell("acknowledged", message.id);
  send();
  takeAhead();
  schedulePresence();
  return true;
}

function takeRefusal(message: RefuseMessage) {
  if (connection!.refused.indexOf(message.id) !== -1) {
    connection!.refused.splice(connection!.refused.indexOf(message.id), 1);
    return true;
  }
  if (!answers(message.id)) {
    return false;
  }
  // an open composition is a step too, and goes out before the rest
  tell("settle");
  // transactions sent after it were made on top of it, so they go too
  flush();
  const taken = unanswered().map((transaction) => transaction.id);
  connection!.inFlight = null;
  connection!.queue = [];
  if (!rollback(taken)) {
    return false;
  }
  refuse("unsupportedEdit", {
    transaction: message.id,
    detail: message.reason === undefined ? null : message.reason,
  });
  changed();
  return true;
}

function takeTransaction(message: RemoteTransactionMessage) {
  tell("settle");
  flush();
  let remote: Rebased = { ops: message.ops, conflict: -1 };
  if (unanswered().length > 0) {
    if (connection!.transform === null) {
      // the session ordered it before what this page has unanswered,
      // and the page has no transform: the host renders it again
      odr.onError!(codes.unnameableEdit || 0, messages.unnameableEdit);
      disconnect();
      return false;
    }
    remote = rebase(message.ops);
  }
  if (remote.conflict !== -1) {
    const pending = unanswered();
    const dropped = pending.slice(remote.conflict);
    if (dropped[0] === connection!.inFlight) {
      connection!.refused.push(connection!.inFlight.id);
      connection!.inFlight = null;
    }
    connection!.queue = connection!.queue.filter(
      (transaction) => dropped.indexOf(transaction) === -1,
    );
    const ids = dropped.map((transaction) => transaction.id);
    if (!rollback(ids)) {
      return false;
    }
    refuse("EditConflict", {
      transaction: ids[0],
      detail: remote.reason,
    });
  }
  if (!ask("applyRemote", remote.ops)) {
    odr.onError!(codes.unnameableEdit || 0, messages.unnameableEdit);
    disconnect();
    return false;
  }
  remember(message.revision, message.ops);
  connection!.revision = message.revision;
  movePeers(remote.ops);
  followAuthor(message.client, message.revision, remote.ops);
  send();
  takeAhead();
  changed();
  return true;
}

/// What the host pushes, as an object or its JSON. False for a message the page
/// cannot take, which ends the connection.
export function receive(message: SessionMessage | string) {
  if (typeof message === "string") {
    message = JSON.parse(message);
  }
  if (connection === null || message === null || typeof message !== "object") {
    return false;
  }
  switch (message.type) {
    case "ack":
      return takeAck(message);
    case "refuse":
      return takeRefusal(message);
    case "transaction":
      return takeTransaction(message);
    case "presence":
      return takePresence(message);
    default:
      return false;
  }
}
