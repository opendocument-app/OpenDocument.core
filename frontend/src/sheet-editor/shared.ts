// What the editors of a page share: one history of the steps on all sheets,
// in the order taken, and what a connected page keeps of it.

import { odr } from "../odr.ts";
import type { Op, SentLog } from "../odr.ts";

/// An edit on the undo history, on the sheet of `table`, or on the sheets
/// themselves where that is null.
export interface HistoryEntry {
  sheet: number;
  table: HTMLElement | null;
  ops: Op[];
  /// Runs an undo or a redo.
  replay(move: () => void): void;
  undo(): void;
  redo(): void;
}

export interface Shared {
  history: HistoryEntry[];
  undone: HistoryEntry[];
  /// the steps before it hold another participant's edits, which undo does
  /// not reach
  floor: number;
  readonly sent: SentLog;
  connected: boolean;
  /// while the page applies another participant's ops: what the editors
  /// record then is not sent
  remote: boolean;
  /// the ops whose `from` leaves out some of what they replaced
  readonly partial: WeakSet<Op>;
  /// a drawn line is `<client>:<n>`, as an element the text editor creates
  client: number;
}

export let shared: Shared;

/// Starts the history, ahead of the first editor.
export function share(sent: SentLog) {
  shared = {
    history: [],
    undone: [],
    floor: 0,
    sent,
    connected: false,
    remote: false,
    partial: new WeakSet(),
    client: Math.floor(Math.random() * 0x7fffffff),
  };
}

/// Puts @p entry on the history; a connected page sends its ops.
export function record(entry: HistoryEntry) {
  shared.history.push(entry);
  shared.undone = [];
  if (!shared.remote) {
    shared.sent.remember(odr.editing.submit(entry.ops), entry.ops, () => {
      entry.undo();
      shared.history.splice(shared.history.lastIndexOf(entry), 1);
    });
  }
}
