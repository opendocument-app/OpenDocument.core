// Where the other participants are, and telling them where this page is. See
// `docs/design/collaborative-editing.md`.

import type { Editor, Op, ShownSelection } from "../odr.ts";
import type {
  EditSelection,
  Peer,
  PeerLeftMessage,
  RemotePresenceMessage,
} from "../../page-api";
import { caretAfter, moved } from "./selection.ts";
import { Part } from "../lifecycle.ts";
import type { EditingMode } from "./editing.ts";

interface PeerState extends Peer {
  /// The revision of its own edit that last moved it.
  movedAt: number;
}

type Resolver = Editor & Required<Pick<Editor, "resolveSelection">>;

const COLORS = [
  "#d93025",
  "#1a73e8",
  "#188038",
  "#e37400",
  "#9334e6",
  "#007b83",
  "#c5221f",
  "#b06000",
];

export class Presence extends Part<EditingMode> {
  // Where the other participants are, as each last said and moved since by
  // what the page applied. See `collaborative-editing.md`.
  private readonly peers = new Map<number, PeerState>();
  private followed: number | null = null;
  private presenceFrame = false;
  private drawFrame = false;

  /// What a host is told of the local selection: at most once a frame, only
  /// when it changed, and only while every transaction is answered, so that
  /// it is taken at the revision it names.
  private readonly sendPresence = () => {
    this.presenceFrame = false;
    if (
      this.owner.connection.session === null ||
      this.owner.connection.unanswered().length > 0 ||
      this.owner.connection.session.outgoing !== null
    ) {
      return;
    }
    // an editor that cannot say where its selection is says nothing
    const tells = this.owner.editors.all.filter(
      (editor) => typeof editor.presence === "function",
    );
    if (tells.length === 0) {
      return;
    }
    let selection: EditSelection | null = null;
    for (let i = tells.length - 1; i >= 0 && selection === null; --i) {
      selection = tells[i].presence!();
    }
    const key = JSON.stringify(selection);
    if (key === this.owner.connection.session.presence) {
      return;
    }
    this.owner.connection.session.presence = key;
    this.owner.connection.session.submit({
      type: "presence",
      client: this.owner.connection.session.client,
      seq: ++this.owner.connection.session.presenceSeq,
      base: this.owner.connection.session.revision,
      selection,
    });
  };

  readonly schedulePresence = () => {
    if (this.owner.connection.session !== null && !this.presenceFrame) {
      this.presenceFrame = true;
      this.context.frame(this.sendPresence);
    }
  };

  /// The editor that shows a selection on the page, null for none.
  private resolver(): Resolver | null {
    for (let i = this.owner.editors.all.length - 1; i >= 0; --i) {
      if (typeof this.owner.editors.all[i].resolveSelection === "function") {
        return this.owner.editors.all[i] as Resolver;
      }
    }
    return null;
  }

  /// Hands every peer to `highlight.ts`, which asks the editor each time it
  /// draws where the selection shows: `{ranges, caret, boxes}`.
  private readonly drawPeers = () => {
    this.drawFrame = false;
    const editor = this.resolver();
    if (this.parts.highlight === undefined || editor === null) {
      return;
    }
    const keys: Record<string, boolean> = {};
    this.peers.forEach((peer) => {
      const key = `peer-${String(peer.client).replace(/[^0-9A-Za-z_-]/g, "_")}`;
      keys[key] = true;
      this.parts.highlight!.set(key, {
        color: peer.color,
        label: peer.name,
        where: JSON.stringify(peer.selection),
        resolve() {
          return peer.selection === null
            ? null
            : editor.resolveSelection(peer.selection);
        },
        reveal: () => {
          this.reveal(editor, peer);
        },
      });
    });
    this.parts.highlight.keys().forEach((key) => {
      if (/^peer-/.test(key) && !keys[key]) {
        this.parts.highlight!.remove(key);
      }
    });
    if (this.followed !== null && this.peers.has(this.followed)) {
      this.reveal(editor, this.peers.get(this.followed)!);
    }
  };

  /// Brings @p peer's selection into view: its page turned to and its chunk
  /// laid out first, where it is in one the page has not.
  private reveal(editor: Resolver, peer: PeerState) {
    let shown: ShownSelection | null =
      peer.selection === null ? null : editor.resolveSelection(peer.selection);
    if (!shown) {
      return;
    }
    if (shown.target && this.parts.chunks !== undefined) {
      this.parts.chunks.show(shown.target);
      shown = editor.resolveSelection(peer.selection!)!;
    }
    const box = (shown.boxes || [])[0];
    const node = shown.caret
      ? shown.caret.startContainer
      : box && box.nodeType === 1
        ? (box as Element)
        : shown.target;
    if (node) {
      this.context.port.reveal(
        node.nodeType === 1 ? (node as Element) : node.parentElement!,
        { block: "nearest", inline: "nearest" },
      );
    }
  }

  private schedulePeers() {
    if (!this.drawFrame) {
      this.drawFrame = true;
      this.context.frame(this.drawPeers);
    }
  }

  private movedPast(selection: EditSelection | null, ops: Op[]) {
    return moved(
      selection,
      ops,
      this.owner.connection.session!.movePosition,
      (points) => this.owner.editors.ask("precedes", points),
    );
  }

  /// Every peer's selection moved past @p ops, which the page just applied.
  readonly movePeers = (ops: Op[]) => {
    this.peers.forEach((peer) => {
      peer.selection = this.movedPast(peer.selection, ops);
    });
    if (this.peers.size > 0) {
      this.schedulePeers();
    }
  };

  takePresence(message: RemotePresenceMessage | PeerLeftMessage) {
    if (message.client === this.owner.connection.session!.client) {
      return true;
    }
    const pending = this.owner.connection.session!.ahead.get(message.client);
    if (
      message.seq! <=
        this.owner.connection.session!.presenceSeen.get(message.client)! ||
      (pending !== undefined && message.seq! <= pending.seq)
    ) {
      return true;
    }
    let peer = this.peers.get(message.client);
    if (message.selection === null) {
      // an update that waited for a revision must not bring it back
      this.owner.connection.session!.presenceSeen.set(
        message.client,
        message.seq === undefined
          ? Math.max(
              this.owner.connection.session!.presenceSeen.get(message.client) ||
                0,
              pending === undefined ? 0 : pending.seq,
            )
          : message.seq,
      );
      this.owner.connection.session!.ahead.delete(message.client);
      if (this.peers.delete(message.client)) {
        this.schedulePeers();
      }
      return true;
    }
    if (peer !== undefined && message.base < peer.movedAt) {
      return true;
    }
    if (message.base > this.owner.connection.session!.revision) {
      // it overtook a transaction it was taken after
      this.owner.connection.session!.ahead.set(message.client, message);
      return true;
    }
    const since = this.owner.connection.appliedSince(message.base);
    if (peer === undefined) {
      peer = { client: message.client, movedAt: -1 } as PeerState;
      this.peers.set(message.client, peer);
    }
    this.owner.connection.session!.presenceSeen.set(
      message.client,
      message.seq,
    );
    this.owner.connection.session!.ahead.delete(message.client);
    peer.name = typeof message.name === "string" ? message.name : "";
    // the color goes into a stylesheet
    peer.color =
      typeof message.color === "string" && CSS.supports("color", message.color)
        ? message.color
        : COLORS[Math.abs(message.client) % COLORS.length];
    peer.selection =
      since === null ? null : this.movedPast(message.selection, since);
    this.schedulePeers();
    return true;
  }

  /// Takes the presence updates that waited for the revision they name.
  takeAhead() {
    const session = this.owner.connection.session;
    if (session === null) {
      return;
    }
    session.ahead.forEach((message, client) => {
      if (message.base <= session.revision) {
        session.ahead.delete(client);
        this.takePresence(message);
      }
    });
  }

  /// The other participants, their selections where this page shows them now.
  readonly listPeers = (): Peer[] => {
    return Array.from(this.peers.values()).map((peer) => ({
      client: peer.client,
      name: peer.name,
      color: peer.color,
      selection: peer.selection,
    }));
  };

  /// Keeps @p client's selection in view as it moves; null stops.
  readonly follow = (client: number | null | undefined) => {
    this.followed = client === null || client === undefined ? null : client;
    if (this.followed !== null) {
      this.schedulePeers();
    }
    return this.followed === null || this.peers.has(this.followed);
  };

  clearPeers() {
    this.peers.clear();
    this.followed = null;
    this.drawPeers();
  }

  /// Notes the edit @p ops of revision @p revision that @p client made: its caret
  /// goes with what it typed, not with its next update.
  followAuthor(client: number | undefined, revision: number, ops: Op[]) {
    const author = this.peers.get(client!);
    if (author !== undefined && ops.length > 0) {
      const caret = caretAfter(ops);
      if (caret !== null) {
        author.selection = caret;
      }
      author.movedAt = revision;
    }
  }

  start() {
    this.context.listen(document, "selectionchange", this.schedulePresence);
  }
}
