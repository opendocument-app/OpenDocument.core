// The editors of the page, one per sheet, and what all of them do at once.

import { markLinked } from "./formula-cells.ts";
import type { SheetEditor } from "./sheet.ts";
import { Part } from "../lifecycle.ts";
import type { WorkbookEditor } from "./workbook-editor.ts";

export function isIndex(value: number, end: number) {
  return Number.isInteger(value) && value >= 0 && value < end;
}

export class Editors extends Part<WorkbookEditor> {
  /// In the order of the sheets.
  all: SheetEditor[] = [];

  /// The editor of each sheet by its element, one the page has taken out too.
  readonly ofElement = new WeakMap<HTMLElement, SheetEditor>();

  /// Has every sheet compute its formulas, or mark their results stale.
  /// An edit of one reaches the formulas of the others.
  readonly repaintAll = () => {
    const linked = this.all.map((editor) => editor.formulas.linked());
    markLinked(linked);
    this.all.forEach((editor, i) => {
      editor.formulas.repaint(linked[i]);
    });
  };

  /// Has every sheet read its formulas off the page, ahead of an edit that
  /// moves what they name.
  readonly captureFormulas = () => {
    this.all.forEach((editor) => {
      editor.formulas.formulaCells();
    });
  };

  /// Commits the open editor, whichever sheet it is on.
  readonly finish = () => {
    this.all.forEach((editor) => {
      editor.overlay.finish();
    });
  };

  /// Takes the open editor away without a commit.
  readonly close = () => {
    this.all.forEach((editor) => {
      editor.overlay.close();
    });
  };

  editorOf(index: number) {
    return this.all.find((editor) => editor.sheet.index === index) ?? null;
  }

  /// The editor of the sheet the reader is in, which `odr.sheet` answers for.
  active() {
    const current = this.parts.sheets!.current();
    return (
      this.all.find((editor) => editor.sheet.api === current) ?? this.all[0]
    );
  }
}
