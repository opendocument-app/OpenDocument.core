// Streaming the page's edits to a session, and taking what it answers and
// what the others did. See `docs/design/collaborative-editing.md` decision 3.

import type { Op } from "../../odr.ts";
import type {
  AckMessage,
  EditHost,
  PresenceMessage,
  RefuseMessage,
  RemoteTransactionMessage,
  SessionMessage,
  TransactionMessage,
} from "../../../page-api";
import { Part } from "../../lifecycle.ts";
import type { Editing } from "../editing.ts";

/// What `rebase` answers: `conflict` is -1 for none.
interface Rebased {
  ops: Op[];
  conflict: number;
  reason?: string | null;
}

export class Streaming extends Part<Editing> {
  // what the host pushed since a composition stands in the way, in its order
  private waiting: SessionMessage[] = [];

  private get outbox() {
    return this.owner.outbox;
  }

  /// Of a page that is connected.
  private get session() {
    return this.outbox.session!;
  }

  private get editor() {
    return this.owner.editor;
  }

  /// Rewrites the unanswered transactions to run after @p remote, which the
  /// session ordered before them, and answers @p remote rewritten to run
  /// after them, with where the first that conflicts sits, -1 for none. The
  /// session refuses that one, and the page takes it back with all after it;
  /// @p remote then runs after the ones before it.
  private rebase(remote: Op[]): Rebased {
    const pending = this.outbox.unanswered();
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
      this.editor?.rebase?.({
        transaction: pending[i].id,
        ops: pending[i].ops,
      });
    }
    return { ops: remote, conflict: -1 };
  }

  /// Takes back @p transactions, newest first; false where the editor could
  /// not, which ends the connection.
  private rollback(transactions: number[]) {
    return (
      (this.editor?.rollback?.(transactions) ?? true) ||
      this.fail("unnameableEdit")
    );
  }

  /// Tells the host that the page left the state of the session, and ends the
  /// connection.
  private fail(reason: "unnameableEdit" | "EditConflict") {
    const refused = this.owner.callbacks.refusal(reason);
    this.context.emit("onError", refused.code, refused.message);
    this.disconnect();
    return false;
  }

  readonly connect = (host?: EditHost) => {
    host ??= {};
    // an editor without `connect` would drop every edit, and edits made
    // before connecting never reach the session
    if (
      !this.owner.mode.editable ||
      this.editor?.connect === undefined ||
      this.editor.operations().length > 0
    ) {
      return false;
    }
    this.outbox.session = {
      submit:
        typeof host.submit === "function"
          ? host.submit
          : (message: TransactionMessage | PresenceMessage) => {
              this.owner.callbacks.fire(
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
    const connected = this.outbox.session;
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
    this.editor.connect(connected.client);
    this.owner.presence.schedulePresence();
    return true;
  };

  /// Goes back to recording only; what is still unanswered stays applied.
  readonly disconnect = () => {
    if (this.outbox.session !== null) {
      this.outbox.session = null;
      this.waiting = [];
      this.owner.presence.clearPeers();
      this.editor?.disconnect?.();
    }
  };

  /// Sends @p ops, which the page applied; answers the id of the transaction they
  /// travel in, null where nothing is connected.
  readonly submit = (ops: Op[]) => {
    if (this.outbox.session === null || ops.length === 0) {
      return null;
    }
    const id = this.outbox.gather(ops);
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
      return this.fail("EditConflict");
    }
    if (!this.answers(message.id)) {
      return false;
    }
    this.outbox.remember(message.revision, this.session.inFlight!.ops);
    this.session.revision = message.revision;
    this.session.inFlight = null;
    this.editor?.acknowledged?.(message.id);
    this.outbox.send();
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
    this.editor?.settle?.();
    // transactions sent after it were made on top of it, so they go too
    this.outbox.flush();
    if (this.outbox.session === null) {
      return false;
    }
    const taken = this.outbox.unanswered().map((transaction) => transaction.id);
    this.session.inFlight = null;
    this.session.queue = [];
    if (!this.rollback(taken)) {
      return false;
    }
    this.owner.callbacks.refuse("unsupportedEdit", {
      transaction: message.id,
      detail: message.reason === undefined ? null : message.reason,
    });
    this.owner.changed();
    return true;
  }

  private takeTransaction(message: RemoteTransactionMessage) {
    this.editor?.settle?.();
    this.outbox.flush();
    // each call of the host may end the connection
    if (this.outbox.session === null) {
      return false;
    }
    let remote: Rebased = { ops: message.ops, conflict: -1 };
    if (this.outbox.unanswered().length > 0) {
      if (this.session.transform === null) {
        // the session ordered it before what this page has unanswered,
        // and the page has no transform: the host renders it again
        return this.fail("unnameableEdit");
      }
      remote = this.rebase(message.ops);
    }
    if (remote.conflict !== -1) {
      const pending = this.outbox.unanswered();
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
      this.owner.callbacks.refuse("EditConflict", {
        transaction: ids[0],
        detail: remote.reason,
      });
      if (this.outbox.session === null) {
        return false;
      }
    }
    if (!this.editor?.applyRemote?.(remote.ops)) {
      return this.fail("unnameableEdit");
    }
    if (this.outbox.session === null) {
      return true;
    }
    this.outbox.remember(message.revision, message.ops);
    this.session.revision = message.revision;
    this.owner.presence.movePeers(remote.ops);
    this.owner.presence.followAuthor(
      message.client,
      message.revision,
      remote.ops,
    );
    this.outbox.send();
    this.owner.presence.takeAhead();
    this.owner.changed();
    return true;
  }

  /// What the host pushes, as an object or its JSON. False for a message the page
  /// cannot take, which ends the connection.
  readonly receive = (message: SessionMessage | string) => {
    if (typeof message === "string") {
      message = JSON.parse(message);
    }
    if (
      this.outbox.session === null ||
      message === null ||
      typeof message !== "object"
    ) {
      return false;
    }
    if (this.awaits(message)) {
      this.waiting.push(message);
      return true;
    }
    return this.take(message);
  };

  /// Whether @p message has to wait for the end of a composition.
  private awaits(message: SessionMessage) {
    return (
      /^(ack|refuse|transaction)$/.test(message.type) &&
      (this.waiting.length > 0 ||
        (message.type === "transaction" &&
          (this.editor?.awaitsComposition?.(message.ops, this.takeWaiting) ??
            false)))
    );
  }

  private readonly takeWaiting = () => {
    const waiting = this.waiting;
    this.waiting = [];
    for (const message of waiting) {
      if (this.outbox.session === null) {
        return;
      }
      if (this.awaits(message)) {
        this.waiting.push(message);
      } else if (!this.take(message) && this.outbox.session !== null) {
        this.fail("unnameableEdit");
      }
    }
  };

  private take(message: SessionMessage) {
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
  }
}
