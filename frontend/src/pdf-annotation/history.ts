// What is pending: the marks added, the marks of the file erased and the page
// ops, with the steps to undo and redo.

import type {
  Entry,
  Erasure,
  PageOp,
  PendingMark,
  SavedMark,
} from "./types.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

/// What `pending` holds besides marks: `erasure`s, and `{id, type: "page",
/// op, index, to, degrees}`, an op on the arrangement as the ones before it
/// left it.
export function isMark(entry: Entry): entry is PendingMark {
  return entry.type !== "erase" && !isPageOp(entry);
}

export function isPageOp(entry: Entry): entry is PageOp {
  return entry.type === "page";
}

export class History extends Part<Annotations> {
  // never changed in place, since `past` and `undone` hold earlier ones
  pending: Entry[] = [];

  // what `pending` was before each change, newest last
  past: Entry[][] = [];

  // what `undo` took, newest last; any other change drops it
  undone: Entry[][] = [];
  private nextId = 1;

  newId(): number {
    return this.nextId++;
  }

  /// Makes @p next what is pending, as one step of the history.
  commit(next: Entry[]) {
    this.past.push(this.pending);
    this.pending = next;
    this.undone = [];
  }

  add(annotation: Entry) {
    this.commit(this.pending.concat([annotation]));
  }

  /// Makes @p next what is pending, within the last step.
  amend(next: Entry[]) {
    this.pending = next;
  }

  /// Steps through the history; false at its end.
  private step(from: Entry[][], to: Entry[][]): boolean {
    if (from.length === 0) {
      return false;
    }
    to.push(this.pending);
    this.pending = from.pop()!;
    return true;
  }

  undo(): boolean {
    return this.step(this.past, this.undone);
  }

  redo(): boolean {
    return this.step(this.undone, this.past);
  }

  /// Drops what is pending and the steps; false where there is none.
  forget(): boolean {
    if (this.pending.length + this.past.length + this.undone.length === 0) {
      return false;
    }
    this.pending = [];
    this.past = [];
    this.undone = [];
    return true;
  }

  isErased(page: number, saved: string): boolean {
    return this.pending.some(
      (a) => a.type === "erase" && a.page === page && a.saved === saved,
    );
  }

  /// The entry of `pending` that takes a saved @p mark off the file.
  readonly erasure = (mark: SavedMark): Erasure => {
    return {
      id: this.newId(),
      type: "erase",
      page: mark.page,
      saved: mark.saved,
    };
  };
}
