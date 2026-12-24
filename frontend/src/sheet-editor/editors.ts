// The editors of the page, one per sheet, and calls to each or to the one of
// the sheet the reader is in.

import type { SheetEditor } from "./sheet.ts";
import { Part } from "../lifecycle.ts";
import type { SheetEditing } from "./sheet-editing.ts";

type CallName = Exclude<keyof SheetEditor, "sheet">;

type EditorCalls = {
  [K in CallName]: (
    ...args: Parameters<SheetEditor[K]>
  ) => ReturnType<SheetEditor[K]>;
};

export function isIndex(value: number, end: number) {
  return Number.isInteger(value) && value >= 0 && value < end;
}

export class Editors extends Part<SheetEditing> {
  /// In the order of the sheets.
  all: SheetEditor[] = [];

  /// The editor of each table, one the page has taken out too.
  readonly ofTable = new WeakMap<HTMLElement, SheetEditor>();

  /// Has every sheet compute its formulas, or mark their results stale.
  readonly repaintAll = this.onEach("repaint");

  /// Has every sheet read its formulas off the page, ahead of an edit that
  /// moves what they name.
  readonly captureFormulas = this.onEach("captureFormulas");

  setEditors(next: SheetEditor[]) {
    this.all = next;
  }

  editorOf(index: number) {
    for (let i = 0; i < this.all.length; ++i) {
      if (this.all[i].index() === index) {
        return this.all[i];
      }
    }
    return null;
  }

  /// The editor of the sheet the reader is in, which `odr.sheet` answers for.
  active() {
    for (let i = 0; i < this.all.length; ++i) {
      if (this.all[i].sheet === this.api.sheet) {
        return this.all[i];
      }
    }
    return this.all[0];
  }

  onEach<K extends CallName>(name: K) {
    return (...args: Parameters<SheetEditor[K]>) => {
      this.all.forEach((editor) => {
        (editor as EditorCalls)[name](...args);
      });
    };
  }

  onActive<K extends CallName>(name: K) {
    return (...args: Parameters<SheetEditor[K]>) => {
      return (this.active() as EditorCalls)[name](...args);
    };
  }
}
