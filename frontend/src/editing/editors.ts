// The editors of the formats, and what is asked of them.

import type { Editor, Op } from "../odr.ts";
import { Part } from "../lifecycle.ts";
import type { EditingMode } from "./editing.ts";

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

export class Editors extends Part<EditingMode> {
  readonly all: Editor[] = [];

  /// Whether any editor answered @p name, given @p argument where there is
  /// one; the one attached last is asked first.
  ask<K extends EditorCall>(name: K, argument?: EditorArgument<K>) {
    for (let i = this.all.length - 1; i >= 0; --i) {
      const editor = this.all[i];
      if (
        typeof editor[name] === "function" &&
        (editor[name] as (argument?: EditorArgument<K>) => unknown)(argument)
      ) {
        return true;
      }
    }
    return false;
  }

  tell<K extends EditorCall>(name: K, argument?: EditorArgument<K>) {
    for (let i = 0; i < this.all.length; ++i) {
      if (typeof this.all[i][name] === "function") {
        (this.all[i][name] as (argument?: EditorArgument<K>) => unknown)(
          argument,
        );
      }
    }
  }

  /// What every editor would hand a save, in the order they attached.
  operations() {
    const ops: Op[] = [];
    for (let i = 0; i < this.all.length; ++i) {
      const mine = this.all[i].operations();
      for (let j = 0; j < mine.length; ++j) {
        ops.push(mine[j]);
      }
    }
    return ops;
  }

  /// Hands @p name to the last editor that has it, refusing where none does.
  delegate<K extends EditorCall>(name: K, argument?: EditorArgument<K>) {
    for (let i = this.all.length - 1; i >= 0; --i) {
      if (typeof this.all[i][name] === "function") {
        return (
          (this.all[i][name] as (argument?: EditorArgument<K>) => unknown)(
            argument,
          ) === true
        );
      }
    }
    this.owner.host.refuse("unsupportedEdit", null);
    return false;
  }

  /// Tells the host that a log moved.
  readonly changed = () => {
    const count = this.operations().length;
    this.owner.host.fire("onEditChange", {
      dirty: count > 0,
      operations: count,
      canUndo: this.ask("canUndo"),
      canRedo: this.ask("canRedo"),
    });
  };
}
