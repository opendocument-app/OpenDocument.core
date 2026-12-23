// Where the other participants are, and telling them where this page is. See
// `docs/design/collaborative-editing.md`.

import { odr } from "../odr.ts";
import type { Editor, Op, ShownSelection } from "../odr.ts";
import type {
  EditSelection,
  Peer,
  PeerLeftMessage,
  RemotePresenceMessage,
} from "../../page-api";
import { appliedSince, connection, unanswered } from "./connection.ts";
import { ask, editors } from "./editors.ts";
import { caretAfter, moved } from "./selection.ts";

interface PeerState extends Peer {
  /// The revision of its own edit that last moved it.
  movedAt: number;
}

type Resolver = Editor & Required<Pick<Editor, "resolveSelection">>;

// Where the other participants are, as each last said and moved since by
// what the page applied. See `collaborative-editing.md`.
const peers = new Map<number, PeerState>();
let followed: number | null = null;
let presenceFrame = 0;
let drawFrame = 0;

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

/// What a host is told of the local selection: at most once a frame, only
/// when it changed, and only while every transaction is answered, so that
/// it is taken at the revision it names.
function sendPresence() {
  presenceFrame = 0;
  if (
    connection === null ||
    unanswered().length > 0 ||
    connection.outgoing !== null
  ) {
    return;
  }
  // an editor that cannot say where its selection is says nothing
  const tells = editors.filter(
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
  if (key === connection.presence) {
    return;
  }
  connection.presence = key;
  connection.submit({
    type: "presence",
    client: connection.client,
    seq: ++connection.presenceSeq,
    base: connection.revision,
    selection,
  });
}

export function schedulePresence() {
  if (connection !== null && presenceFrame === 0) {
    presenceFrame = requestAnimationFrame(sendPresence);
  }
}

/// The editor that shows a selection on the page, null for none.
function resolver(): Resolver | null {
  for (let i = editors.length - 1; i >= 0; --i) {
    if (typeof editors[i].resolveSelection === "function") {
      return editors[i] as Resolver;
    }
  }
  return null;
}

/// Hands every peer to `odr.highlight`, which asks the editor each time it
/// draws where the selection shows: `{ranges, caret, boxes}`.
function drawPeers() {
  drawFrame = 0;
  const editor = resolver();
  if (odr.highlight === undefined || editor === null) {
    return;
  }
  const keys: Record<string, boolean> = {};
  peers.forEach((peer) => {
    const key = `peer-${String(peer.client).replace(/[^0-9A-Za-z_-]/g, "_")}`;
    keys[key] = true;
    odr.highlight!.set(key, {
      color: peer.color,
      label: peer.name,
      where: JSON.stringify(peer.selection),
      resolve() {
        return peer.selection === null
          ? null
          : editor.resolveSelection(peer.selection);
      },
      reveal() {
        reveal(editor, peer);
      },
    });
  });
  odr.highlight.keys().forEach((key) => {
    if (/^peer-/.test(key) && !keys[key]) {
      odr.highlight!.remove(key);
    }
  });
  if (followed !== null && peers.has(followed)) {
    reveal(editor, peers.get(followed)!);
  }
}

/// Brings @p peer's selection into view: its page turned to and its chunk
/// laid out first, where it is in one the page has not.
function reveal(editor: Resolver, peer: PeerState) {
  let shown: ShownSelection | null =
    peer.selection === null ? null : editor.resolveSelection(peer.selection);
  if (!shown) {
    return;
  }
  if (shown.target && odr.chunks !== undefined) {
    odr.chunks.show(shown.target);
    shown = editor.resolveSelection(peer.selection!)!;
  }
  const box = (shown.boxes || [])[0];
  const node = shown.caret
    ? shown.caret.startContainer
    : box && box.nodeType === 1
      ? (box as Element)
      : shown.target;
  if (node) {
    (node.nodeType === 1
      ? (node as Element)
      : node.parentElement!
    ).scrollIntoView({
      block: "nearest",
      inline: "nearest",
    });
  }
}

function schedulePeers() {
  if (drawFrame === 0) {
    drawFrame = requestAnimationFrame(drawPeers);
  }
}

function movedPast(selection: EditSelection | null, ops: Op[]) {
  return moved(selection, ops, connection!.movePosition, (points) =>
    ask("precedes", points),
  );
}

/// Every peer's selection moved past @p ops, which the page just applied.
export function movePeers(ops: Op[]) {
  peers.forEach((peer) => {
    peer.selection = movedPast(peer.selection, ops);
  });
  if (peers.size > 0) {
    schedulePeers();
  }
}

export function takePresence(message: RemotePresenceMessage | PeerLeftMessage) {
  if (message.client === connection!.client) {
    return true;
  }
  const pending = connection!.ahead.get(message.client);
  if (
    message.seq! <= connection!.presenceSeen.get(message.client)! ||
    (pending !== undefined && message.seq! <= pending.seq)
  ) {
    return true;
  }
  let peer = peers.get(message.client);
  if (message.selection === null) {
    // an update that waited for a revision must not bring it back
    connection!.presenceSeen.set(
      message.client,
      message.seq === undefined
        ? Math.max(
            connection!.presenceSeen.get(message.client) || 0,
            pending === undefined ? 0 : pending.seq,
          )
        : message.seq,
    );
    connection!.ahead.delete(message.client);
    if (peers.delete(message.client)) {
      schedulePeers();
    }
    return true;
  }
  if (peer !== undefined && message.base < peer.movedAt) {
    return true;
  }
  if (message.base > connection!.revision) {
    // it overtook a transaction it was taken after
    connection!.ahead.set(message.client, message);
    return true;
  }
  const since = appliedSince(message.base);
  if (peer === undefined) {
    peer = { client: message.client, movedAt: -1 } as PeerState;
    peers.set(message.client, peer);
  }
  connection!.presenceSeen.set(message.client, message.seq);
  connection!.ahead.delete(message.client);
  peer.name = typeof message.name === "string" ? message.name : "";
  // the color goes into a stylesheet
  peer.color =
    typeof message.color === "string" && CSS.supports("color", message.color)
      ? message.color
      : COLORS[Math.abs(message.client) % COLORS.length];
  peer.selection = since === null ? null : movedPast(message.selection, since);
  schedulePeers();
  return true;
}

/// Takes the presence updates that waited for the revision they name.
export function takeAhead() {
  connection!.ahead.forEach((message, client) => {
    if (message.base <= connection!.revision) {
      connection!.ahead.delete(client);
      takePresence(message);
    }
  });
}

document.addEventListener("selectionchange", schedulePresence);

/// The other participants, their selections where this page shows them now.
export function listPeers(): Peer[] {
  return Array.from(peers.values()).map((peer) => ({
    client: peer.client,
    name: peer.name,
    color: peer.color,
    selection: peer.selection,
  }));
}

/// Keeps @p client's selection in view as it moves; null stops.
export function follow(client: number | null | undefined) {
  followed = client === null || client === undefined ? null : client;
  if (followed !== null) {
    schedulePeers();
  }
  return followed === null || peers.has(followed);
}

export function clearPeers() {
  peers.clear();
  followed = null;
  drawPeers();
}

/// Notes the edit @p ops of revision @p revision that @p client made: its caret
/// goes with what it typed, not with its next update.
export function followAuthor(
  client: number | undefined,
  revision: number,
  ops: Op[],
) {
  const author = peers.get(client!);
  if (author !== undefined && ops.length > 0) {
    const caret = caretAfter(ops);
    if (caret !== null) {
      author.selection = caret;
    }
    author.movedAt = revision;
  }
}
