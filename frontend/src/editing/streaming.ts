// Streaming the page's edits to a session, and taking what it answers and
// what the others did. See `docs/design/collaborative-editing.md` decision 3.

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
import { messages } from "./host.ts";
import { Part } from "../lifecycle.ts";
import type { EditingMode } from "./editing.ts";

/// What `rebase` answers: `conflict` is -1 for none.
interface Rebased {
  ops: Op[];
  conflict: number;
  reason?: string | null;
}

export class Streaming extends Part<EditingMode> {
  /// Rewrites the unanswered transactions to run after @p remote, which the
  /// session ordered before them, and answers @p remote rewritten to run
  /// after them, with where the first that conflicts sits, -1 for none. The
  /// session refuses that one, and the page takes it back with all after it;
  /// @p remote then runs after the ones before it.
  private rebase(remote: Op[]): Rebased {
    const pending = this.owner.connection.unanswered();
    for (let i = 0; i < pending.length; ++i) {
      const mine = this.owner.connection.session!.transform!(
        pending[i].ops,
        remote,
        true,
      );
      const theirs = this.owner.connection.session!.transform!(
        remote,
        pending[i].ops,
        false,
      );
      if (
        mine === null ||
        theirs === null ||
        mine.conflict ||
        theirs.conflict
      ) {
        const reason =
          (mine && mine.conflict) || (theirs && theirs.conflict) || null;
        return { ops: remote, conflict: i, reason };
      }
      pending[i].ops = mine.ops!;
      remote = theirs.ops!;
      // a transaction's inverse runs where the remote ops past it do
      this.owner.editors.tell("rebase", {
        transaction: pending[i].id,
        ops: remote,
        transform: this.owner.connection.session!.transform!,
      });
    }
    return { ops: remote, conflict: -1 };
  }

  /// Takes back @p transactions, newest first; false where an editor could
  /// not, which ends the connection.
  private rollback(transactions: number[]) {
    let taken = true;
    for (let i = 0; i < this.owner.editors.all.length; ++i) {
      if (
        typeof this.owner.editors.all[i].rollback === "function" &&
        this.owner.editors.all[i].rollback!(transactions) === false
      ) {
        taken = false;
      }
    }
    if (!taken) {
      this.context.emit(
        "onError",
        this.owner.host.codes.unnameableEdit || 0,
        messages.unnameableEdit,
      );
      this.disconnect();
    }
    return taken;
  }

  readonly connect = (host?: EditHost) => {
    host = host || {};
    // an editor that streams says so; one that does not would drop every
    // edit, and edits made before connecting never reach the session
    const streams = this.owner.editors.all.some(
      (editor) => typeof editor.connect === "function",
    );
    if (!streams || this.owner.editors.operations().length > 0) {
      return false;
    }
    this.owner.connection.session = {
      submit:
        typeof host.submit === "function"
          ? host.submit
          : (message: TransactionMessage | PresenceMessage) => {
              this.owner.host.fire(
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
    };
    const connected = this.owner.connection.session;
    const loading = this.parts.editing.module();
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
    this.owner.editors.tell("connect", connected.client);
    this.owner.presence.schedulePresence();
    return true;
  };

  /// Goes back to recording only; what is still unanswered stays applied.
  readonly disconnect = () => {
    if (this.owner.connection.session !== null) {
      this.owner.connection.session = null;
      this.owner.presence.clearPeers();
      this.owner.editors.tell("disconnect");
    }
  };

  /// Sends @p ops, which the page applied; answers the id of the transaction they
  /// travel in, null where nothing is connected.
  readonly submit = (ops: Op[]) => {
    if (this.owner.connection.session === null || ops.length === 0) {
      return null;
    }
    const id = this.owner.connection.gather(ops);
    this.owner.presence.movePeers(ops);
    return id;
  };

  /// Whether @p id is the transaction the page waits on.
  private answers(id: number) {
    return (
      this.owner.connection.session!.inFlight !== null &&
      id === this.owner.connection.session!.inFlight.id
    );
  }

  private takeAck(message: AckMessage) {
    if (this.owner.connection.session!.refused.indexOf(message.id) !== -1) {
      // the page and the session disagree on what conflicts
      this.context.emit(
        "onError",
        this.owner.host.codes.EditConflict || 0,
        messages.EditConflict,
      );
      this.disconnect();
      return false;
    }
    if (!this.answers(message.id)) {
      return false;
    }
    this.owner.connection.remember(
      message.revision,
      this.owner.connection.session!.inFlight!.ops,
    );
    this.owner.connection.session!.revision = message.revision;
    this.owner.connection.session!.inFlight = null;
    this.owner.editors.tell("acknowledged", message.id);
    this.owner.connection.send();
    this.owner.presence.takeAhead();
    this.owner.presence.schedulePresence();
    return true;
  }

  private takeRefusal(message: RefuseMessage) {
    if (this.owner.connection.session!.refused.indexOf(message.id) !== -1) {
      this.owner.connection.session!.refused.splice(
        this.owner.connection.session!.refused.indexOf(message.id),
        1,
      );
      return true;
    }
    if (!this.answers(message.id)) {
      return false;
    }
    // an open composition is a step too, and goes out before the rest
    this.owner.editors.tell("settle");
    // transactions sent after it were made on top of it, so they go too
    this.owner.connection.flush();
    if (this.owner.connection.session === null) {
      return false;
    }
    const taken = this.owner.connection
      .unanswered()
      .map((transaction) => transaction.id);
    this.owner.connection.session!.inFlight = null;
    this.owner.connection.session!.queue = [];
    if (!this.rollback(taken)) {
      return false;
    }
    this.owner.host.refuse("unsupportedEdit", {
      transaction: message.id,
      detail: message.reason === undefined ? null : message.reason,
    });
    this.owner.editors.changed();
    return true;
  }

  private takeTransaction(message: RemoteTransactionMessage) {
    this.owner.editors.tell("settle");
    this.owner.connection.flush();
    // each call of the host may end the connection
    if (this.owner.connection.session === null) {
      return false;
    }
    let remote: Rebased = { ops: message.ops, conflict: -1 };
    if (this.owner.connection.unanswered().length > 0) {
      if (this.owner.connection.session!.transform === null) {
        // the session ordered it before what this page has unanswered,
        // and the page has no transform: the host renders it again
        this.context.emit(
          "onError",
          this.owner.host.codes.unnameableEdit || 0,
          messages.unnameableEdit,
        );
        this.disconnect();
        return false;
      }
      remote = this.rebase(message.ops);
    }
    if (remote.conflict !== -1) {
      const pending = this.owner.connection.unanswered();
      const dropped = pending.slice(remote.conflict);
      if (dropped[0] === this.owner.connection.session!.inFlight) {
        this.owner.connection.session!.refused.push(
          this.owner.connection.session!.inFlight.id,
        );
        this.owner.connection.session!.inFlight = null;
      }
      this.owner.connection.session!.queue =
        this.owner.connection.session!.queue.filter(
          (transaction) => dropped.indexOf(transaction) === -1,
        );
      const ids = dropped.map((transaction) => transaction.id);
      if (!this.rollback(ids)) {
        return false;
      }
      this.owner.host.refuse("EditConflict", {
        transaction: ids[0],
        detail: remote.reason,
      });
      if (this.owner.connection.session === null) {
        return false;
      }
    }
    if (!this.owner.editors.ask("applyRemote", remote.ops)) {
      this.context.emit(
        "onError",
        this.owner.host.codes.unnameableEdit || 0,
        messages.unnameableEdit,
      );
      this.disconnect();
      return false;
    }
    if (this.owner.connection.session === null) {
      return true;
    }
    this.owner.connection.remember(message.revision, message.ops);
    this.owner.connection.session!.revision = message.revision;
    this.owner.presence.movePeers(remote.ops);
    this.owner.presence.followAuthor(
      message.client,
      message.revision,
      remote.ops,
    );
    this.owner.connection.send();
    this.owner.presence.takeAhead();
    this.owner.editors.changed();
    return true;
  }

  /// What the host pushes, as an object or its JSON. False for a message the page
  /// cannot take, which ends the connection.
  readonly receive = (message: SessionMessage | string) => {
    if (typeof message === "string") {
      message = JSON.parse(message);
    }
    if (
      this.owner.connection.session === null ||
      message === null ||
      typeof message !== "object"
    ) {
      return false;
    }
    switch (message.type) {
      case "ack":
        return this.takeAck(message);
      case "refuse":
        return this.takeRefusal(message);
      case "transaction":
        return this.takeTransaction(message);
      case "presence":
        return this.owner.presence.takePresence(message);
      default:
        return false;
    }
  };
}
