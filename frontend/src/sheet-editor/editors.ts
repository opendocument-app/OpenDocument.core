// The editors of the page, one per sheet, and calls to each or to the one of
// the sheet the reader is in.

import { markLinked } from "./readers.ts";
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
  /// An edit of one reaches the formulas of the others.
  readonly repaintAll = () => {
    const linked = this.all.map((editor) => editor.linked());
    markLinked(linked);
    this.all.forEach((editor, i) => {
      editor.repaint(linked[i].entries);
    });
  };

  /// Has every sheet read its formulas off the page, ahead of an edit that
  /// moves what they name.
  readonly captureFormulas = this.onEach("captureFormulas");

  editorOf(index: number) {
    return this.all.find((editor) => editor.index() === index) ?? null;
  }

  /// The editor of the sheet the reader is in, which `odr.sheet` answers for.
  active() {
    const current = this.parts.sheets!.current();
    return this.all.find((editor) => editor.sheet === current) ?? this.all[0];
  }

  onEach<K extends CallName>(name: K) {
    return (...args: Parameters<SheetEditor[K]>) => {
      this.all.forEach((editor) => {
        (editor as EditorCalls)[name](...args);
      });
    };
  }

  onActive<K extends CallName>(name: K) {
    return (...args: Parameters<SheetEditor[K]>) =>
      (this.active() as EditorCalls)[name](...args);
  }
}
