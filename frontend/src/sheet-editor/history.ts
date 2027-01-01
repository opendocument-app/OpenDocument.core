// What the editors of a page share: one history of the steps on all sheets,
// in the order taken, and what a connected page keeps of it.

import type { Op, SentLog } from "../odr.ts";
import { inverseOf } from "./ops.ts";
import { Part } from "../lifecycle.ts";
import type { WorkbookEditor } from "./workbook-editor.ts";

/// An edit on the undo history, on the sheet of `element`, or on the sheets
/// themselves where that is null.
export interface HistoryEntry {
  sheet: number;
  element: HTMLElement | null;
  ops: Op[];
  /// Runs an undo or a redo.
  replay(move: () => void): void;
  undo(): void;
  redo(): void;
}

export class History extends Part<WorkbookEditor> {
  entries: HistoryEntry[] = [];
  undone: HistoryEntry[] = [];
  /// the steps before it hold another participant's edits, which undo does
  /// not reach
  floor = 0;
  private connected = false;
  /// while the page applies another participant's ops: what the editors
  /// record then is not sent
  applyingRemote = false;
  /// the ops whose `from` leaves out some of what they replaced
  readonly partial = new WeakSet<Op>();
  /// a drawn line is `<client>:<n>`, as an element the text editor creates
  client = Math.floor(Math.random() * 0x7fffffff);

  /// The op that takes @p op back, null for one that has none, or one in
  /// `partial`, which does not say what it held.
  readonly invertOp = (op: Op): Op | null =>
    this.partial.has(op) ? null : inverseOf(op);

  readonly sent: SentLog = this.parts.editing.sentLog(this.invertOp, (ops) =>
    this.owner.remote.applyRemote(ops),
  );

  canUndo() {
    return this.entries.length > this.floor;
  }

  canRedo() {
    return this.undone.length > 0;
  }

  /// Puts @p entry on the history; a connected page sends its ops.
  record(entry: HistoryEntry) {
    this.entries.push(entry);
    this.undone = [];
    if (!this.applyingRemote) {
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

  /// Runs @p apply as a step that no cell reads, and records it; @p ahead runs
  /// before an undo or a redo.
  run(
    step: Pick<HistoryEntry, "sheet" | "element" | "ops">,
    apply: () => void,
    revert: () => void,
    ahead: () => void = () => {},
  ) {
    apply();
    this.record({
      ...step,
      undo: revert,
      redo: apply,
      replay: (move) => {
        ahead();
        move();
        this.parts.editing.changed();
      },
    });
    this.parts.editing.changed();
  }

  /// Takes the last step back, on whichever sheet; false where there is none.
  undo() {
    if (!this.canUndo()) {
      return false;
    }
    const entry = this.entries[this.entries.length - 1];
    const inverse = this.connected
      ? this.parts.editing.inverseOf(entry.ops, this.invertOp)
      : [];
    if (inverse === null) {
      this.parts.editing.refuse("unsupportedEdit", { sheet: entry.sheet });
      return false;
    }
    this.move(true, inverse);
    return true;
  }

  redo() {
    if (!this.canRedo()) {
      return false;
    }
    this.move(false, this.undone[this.undone.length - 1].ops);
    return true;
  }

  /// Takes the last step back, or runs it again, which a connected page sends
  /// as @p ops.
  private move(undoes: boolean, ops: Op[]) {
    const from = undoes ? "entries" : "undone";
    const to = undoes ? "undone" : "entries";
    const entry = this[from].pop()!;
    this[to].push(entry);
    entry.replay(undoes ? entry.undo : entry.redo);
    this.sent.remember(this.parts.editing.submit(ops), ops, () => {
      this[to].splice(this[to].lastIndexOf(entry), 1);
      this[from].push(entry);
      (undoes ? entry.redo : entry.undo)();
    });
  }

  connect(client: number) {
    this.connected = true;
    this.client = client;
    if (this.undone.length > 0) {
      // what they drew has another client's id
      this.undone = [];
      this.parts.editing.changed();
    }
    this.sent.clear();
  }

  disconnect() {
    this.connected = false;
    this.sent.clear();
  }

  /// Follows a save, which holds every step.
  clear() {
    this.entries = [];
    this.undone = [];
    this.floor = 0;
  }
}
