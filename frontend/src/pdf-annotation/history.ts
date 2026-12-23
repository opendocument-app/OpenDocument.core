// What is pending: the marks added, the marks of the file erased and the page
// ops, with the steps to undo and redo.

import type {
  Entry,
  Erasure,
  PageOp,
  PendingMark,
  SavedMark,
} from "./types.ts";

// never changed in place, since `past` and `undone` hold earlier ones
export let pending: Entry[] = [];
// what `pending` was before each change, newest last
export let past: Entry[][] = [];
// what `undo` took, newest last; any other change drops it
export let undone: Entry[][] = [];
let nextId = 1;

export function newId(): number {
  return nextId++;
}

/// Makes @p next what is pending, as one step of the history.
export function commit(next: Entry[]) {
  past.push(pending);
  pending = next;
  undone = [];
}

export function add(annotation: Entry) {
  commit(pending.concat([annotation]));
}

/// Makes @p next what is pending, within the last step.
export function amend(next: Entry[]) {
  pending = next;
}

/// Steps through the history; false at its end.
function step(from: Entry[][], to: Entry[][]): boolean {
  if (from.length === 0) {
    return false;
  }
  to.push(pending);
  pending = from.pop()!;
  return true;
}

export function undo(): boolean {
  return step(past, undone);
}

export function redo(): boolean {
  return step(undone, past);
}

/// Drops what is pending and the steps; false where there is none.
export function forget(): boolean {
  if (pending.length + past.length + undone.length === 0) {
    return false;
  }
  pending = [];
  past = [];
  undone = [];
  return true;
}

/// What `pending` holds besides marks: `erasure`s, and `{id, type: "page",
/// op, index, to, degrees}`, an op on the arrangement as the ones before it
/// left it.
export function isMark(entry: Entry): entry is PendingMark {
  return entry.type !== "erase" && !isPageOp(entry);
}

export function isPageOp(entry: Entry): entry is PageOp {
  return entry.type === "page";
}

export function isErased(page: number, saved: string): boolean {
  return pending.some(
    (a) => a.type === "erase" && a.page === page && a.saved === saved,
  );
}

/// The entry of `pending` that takes a saved @p mark off the file.
export function erasure(mark: SavedMark): Erasure {
  return {
    id: newId(),
    type: "erase",
    page: mark.page,
    saved: mark.saved,
  };
}
