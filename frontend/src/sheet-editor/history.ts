// What the editors of a page share: one history of the steps on all sheets,
// in the order taken, and what a connected page keeps of it.

import type { Op, SentLog } from "../odr.ts";
import { inverseOf } from "./ops.ts";
import { Part } from "../lifecycle.ts";
import type { SheetEditing } from "./sheet-editing.ts";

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

export class History extends Part<SheetEditing> {
  entries: HistoryEntry[] = [];
  undone: HistoryEntry[] = [];
  /// the steps before it hold another participant's edits, which undo does
  /// not reach
  floor = 0;
  connected = false;
  /// while the page applies another participant's ops: what the editors
  /// record then is not sent
  remote = false;
  /// the ops whose `from` leaves out some of what they replaced
  readonly partial = new WeakSet<Op>();
  /// a drawn line is `<client>:<n>`, as an element the text editor creates
  client = Math.floor(Math.random() * 0x7fffffff);

  /// The op that takes @p op back, null for one that has none, or one in
  /// `partial`, which does not say what it held.
  readonly invertOp = (op: Op): Op | null => {
    return this.partial.has(op) ? null : inverseOf(op);
  };

  readonly sent: SentLog = this.parts.editing.sentLog(this.invertOp, (ops) =>
    this.owner.remote.applyRemote(ops),
  );

  /// Puts @p entry on the history; a connected page sends its ops.
  record(entry: HistoryEntry) {
    this.entries.push(entry);
    this.undone = [];
    if (!this.remote) {
      this.sent.remember(
        this.parts.editing.submit(entry.ops),
        entry.ops,
        () => {
          entry.undo();
          this.entries.splice(this.entries.lastIndexOf(entry), 1);
        },
      );
    }
  }
}
