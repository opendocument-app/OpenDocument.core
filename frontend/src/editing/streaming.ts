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
  private get connection() {
    return this.owner.connection;
  }

  /// Of a page that is connected.
  private get session() {
    return this.connection.session!;
  }

  private get editors() {
    return this.owner.editors;
  }

  /// Rewrites the unanswered transactions to run after @p remote, which the
  /// session ordered before them, and answers @p remote rewritten to run
  /// after them, with where the first that conflicts sits, -1 for none. The
  /// session refuses that one, and the page takes it back with all after it;
  /// @p remote then runs after the ones before it.
  private rebase(remote: Op[]): Rebased {
    const pending = this.connection.unanswered();
    for (let i = 0; i < pending.length; ++i) {
      const mine = this.session.transform!(pending[i].ops, remote, true);
      const theirs = this.session.transform!(remote, pending[i].ops, false);
      if (
        mine === null ||
        theirs === null ||
        mine.conflict ||
        theirs.conflict
      ) {
        const reason = mine?.conflict || theirs?.conflict || null;
        return { ops: remote, conflict: i, reason };
      }
      pending[i].ops = mine.ops!;
      remote = theirs.ops!;
      // a transaction's inverse runs where the remote ops past it do
      this.editors.tell("rebase", {
        transaction: pending[i].id,
        ops: remote,
        transform: this.session.transform!,
      });
    }
    return { ops: remote, conflict: -1 };
  }

  /// Takes back @p transactions, newest first; false where an editor could
  /// not, which ends the connection.
  private rollback(transactions: number[]) {
    let taken = true;
    for (const editor of this.editors.all) {
      if (
        typeof editor.rollback === "function" &&
        !editor.rollback(transactions)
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
    host ??= {};
    // an editor that streams says so; one that does not would drop every
    // edit, and edits made before connecting never reach the session
    const streams = this.editors.all.some(
      (editor) => typeof editor.connect === "function",
    );
    if (
      !this.owner.mode.editable ||
      !streams ||
      this.editors.operations().length > 0
    ) {
      return false;
    }
    this.connection.session = {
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
    const connected = this.connection.session;
    const loading = this.parts.editing.module();
    if (loading !== null) {
      loading.then((instance) => {
        if (typeof instance.transform === "function") {
          connected.transform = (ops, applied, appliedFirst) =>
            instance.transform(
              JSON.stringify(ops),
              JSON.stringify(applied),
              appliedFirst,
            );
        }
        if (typeof instance.transformPosition === "function") {
          connected.movePosition = (position, ops, movesWithInsert) =>
            instance.transformPosition(
              JSON.stringify(position),
              JSON.stringify(ops),
              movesWithInsert,
            );
        }
      });
    }
    this.editors.tell("connect", connected.client);
    this.owner.presence.schedulePresence();
    return true;
  };

  /// Goes back to recording only; what is still unanswered stays applied.
  readonly disconnect = () => {
    if (this.connection.session !== null) {
      this.connection.session = null;
      this.owner.presence.clearPeers();
      this.editors.tell("disconnect");
    }
  };

  /// Sends @p ops, which the page applied; answers the id of the transaction they
  /// travel in, null where nothing is connected.
  readonly submit = (ops: Op[]) => {
    if (this.connection.session === null || ops.length === 0) {
      return null;
    }
    const id = this.connection.gather(ops);
    this.owner.presence.movePeers(ops);
    return id;
  };

  /// Whether @p id is the transaction the page waits on.
  private answers(id: number) {
    const inFlight = this.session.inFlight;
    return inFlight !== null && id === inFlight.id;
  }

  private takeAck(message: AckMessage) {
    if (this.session.refused.includes(message.id)) {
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
    this.connection.remember(message.revision, this.session.inFlight!.ops);
    this.session.revision = message.revision;
    this.session.inFlight = null;
    this.editors.tell("acknowledged", message.id);
    this.connection.send();
    this.owner.presence.takeAhead();
    this.owner.presence.schedulePresence();
    return true;
  }

  private takeRefusal(message: RefuseMessage) {
    if (this.session.refused.includes(message.id)) {
      this.session.refused.splice(this.session.refused.indexOf(message.id), 1);
      return true;
    }
    if (!this.answers(message.id)) {
      return false;
    }
    // an open composition is a step too, and goes out before the rest
    this.editors.tell("settle");
    // transactions sent after it were made on top of it, so they go too
    this.connection.flush();
    if (this.connection.session === null) {
      return false;
    }
    const taken = this.connection
      .unanswered()
      .map((transaction) => transaction.id);
    this.session.inFlight = null;
    this.session.queue = [];
    if (!this.rollback(taken)) {
      return false;
    }
    this.owner.host.refuse("unsupportedEdit", {
      transaction: message.id,
      detail: message.reason === undefined ? null : message.reason,
    });
    this.editors.changed();
    return true;
  }

  private takeTransaction(message: RemoteTransactionMessage) {
    this.editors.tell("settle");
    this.connection.flush();
    // each call of the host may end the connection
    if (this.connection.session === null) {
      return false;
    }
    let remote: Rebased = { ops: message.ops, conflict: -1 };
    if (this.connection.unanswered().length > 0) {
      if (this.session.transform === null) {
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
      const pending = this.connection.unanswered();
      const dropped = pending.slice(remote.conflict);
      if (dropped[0] === this.session.inFlight) {
        this.session.refused.push(this.session.inFlight.id);
        this.session.inFlight = null;
      }
      this.session.queue = this.session.queue.filter(
        (transaction) => !dropped.includes(transaction),
      );
      const ids = dropped.map((transaction) => transaction.id);
      if (!this.rollback(ids)) {
        return false;
      }
      this.owner.host.refuse("EditConflict", {
        transaction: ids[0],
        detail: remote.reason,
      });
      if (this.connection.session === null) {
        return false;
      }
    }
    if (!this.editors.ask("applyRemote", remote.ops)) {
      this.context.emit(
        "onError",
        this.owner.host.codes.unnameableEdit || 0,
        messages.unnameableEdit,
      );
      this.disconnect();
      return false;
    }
    if (this.connection.session === null) {
      return true;
    }
    this.connection.remember(message.revision, message.ops);
    this.session.revision = message.revision;
    this.owner.presence.movePeers(remote.ops);
    this.owner.presence.followAuthor(
      message.client,
      message.revision,
      remote.ops,
    );
    this.connection.send();
    this.owner.presence.takeAhead();
    this.editors.changed();
    return true;
  }

  /// What the host pushes, as an object or its JSON. False for a message the page
  /// cannot take, which ends the connection.
  readonly receive = (message: SessionMessage | string) => {
    if (typeof message === "string") {
      message = JSON.parse(message);
    }
    if (
      this.connection.session === null ||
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
