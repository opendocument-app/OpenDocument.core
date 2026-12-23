// The editors of the formats, and what is asked of them.

import type { Editor, Op } from "../odr.ts";
import { fire, refuse } from "./host.ts";

/// The members of an editor that are calls.
type EditorCall = {
  [K in keyof Editor]-?: NonNullable<Editor[K]> extends (
    ...args: never[]
  ) => unknown
    ? K
    : never;
}[keyof Editor];

type EditorArgument<K extends EditorCall> = Editor[K] extends
  ((argument: infer A) => unknown) | undefined
  ? A
  : never;

export const editors: Editor[] = [];

/// Whether any editor answered @p name, given @p argument where there is
/// one; the one attached last is asked first.
export function ask<K extends EditorCall>(
  name: K,
  argument?: EditorArgument<K>,
) {
  for (let i = editors.length - 1; i >= 0; --i) {
    const editor = editors[i];
    if (
      typeof editor[name] === "function" &&
      (editor[name] as (argument?: EditorArgument<K>) => unknown)(argument)
    ) {
      return true;
    }
  }
  return false;
}

export function tell<K extends EditorCall>(
  name: K,
  argument?: EditorArgument<K>,
) {
  for (let i = 0; i < editors.length; ++i) {
    if (typeof editors[i][name] === "function") {
      (editors[i][name] as (argument?: EditorArgument<K>) => unknown)(argument);
    }
  }
}

/// What every editor would hand a save, in the order they attached.
export function operations() {
  const ops: Op[] = [];
  for (let i = 0; i < editors.length; ++i) {
    const mine = editors[i].operations();
    for (let j = 0; j < mine.length; ++j) {
      ops.push(mine[j]);
    }
  }
  return ops;
}

/// Hands @p name to the last editor that has it, refusing where none does.
export function delegate<K extends EditorCall>(
  name: K,
  argument?: EditorArgument<K>,
) {
  for (let i = editors.length - 1; i >= 0; --i) {
    if (typeof editors[i][name] === "function") {
      return (
        (editors[i][name] as (argument?: EditorArgument<K>) => unknown)(
          argument,
        ) === true
      );
    }
  }
  refuse("unsupportedEdit", null);
  return false;
}

/// Tells the host that a log moved.
export function changed() {
  const count = operations().length;
  fire("onEditChange", {
    dirty: count > 0,
    operations: count,
    canUndo: ask("canUndo"),
    canRedo: ask("canRedo"),
  });
}
