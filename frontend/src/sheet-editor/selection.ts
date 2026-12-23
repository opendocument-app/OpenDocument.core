// What the host and the other participants hear of a sheet's selection, and
// how one of theirs shows here.

import type { CellSelection } from "../../page-api";
import { odr } from "../odr.ts";
import type { OutlineBox, ShownSelection } from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import type { CellOverlay } from "./overlay.ts";
import { KEYS, styleOf } from "./styles.ts";
import type { CellStyle } from "./styles.ts";

export class SheetSelection {
  private readonly sheet: EditedSheet;
  private readonly overlay: CellOverlay;
  private lastReported: string | null = null;

  constructor(sheet: EditedSheet, overlay: CellOverlay) {
    this.sheet = sheet;
    this.overlay = overlay;
    sheet.table.addEventListener("odr-sheet-select", () => {
      this.report(false);
      odr.editing.selectionMoved();
    });
  }

  /// What the selected cells agree on: a key per property with one value
  /// across them, and none where they differ.
  summary() {
    const result: Partial<CellStyle> = {};
    const cells = this.sheet.api.selectedCells();
    if (cells.length === 0) {
      return result;
    }
    const styles = cells.map((at) => styleOf(at.cell));
    KEYS.forEach(<K extends keyof CellStyle>(key: K) => {
      for (let i = 1; i < styles.length; ++i) {
        if (styles[i][key] !== styles[0][key]) {
          return;
        }
      }
      result[key] = styles[0][key];
    });
    return result;
  }

  /// Tells the host what the selected cells agree on, where that changed or
  /// @p force is set.
  report(force: boolean) {
    if (!odr.editing.isEnabled()) {
      return;
    }
    const shown = this.summary();
    const key = JSON.stringify(shown);
    if (key === this.lastReported && force !== true) {
      return;
    }
    this.lastReported = key;
    odr.editing.selectionChanged(shown);
  }

  /// The pin and the focus as `collaborative-editing.md` presence item 2
  /// addresses them; a header's row or column spans what the page renders.
  /// Null where nothing is pinned.
  presence(): CellSelection | null {
    const range = this.sheet.api.selection();
    if (range === null) {
      return null;
    }
    const pin = this.sheet.api.pinned();
    // the first and the last row shown may be neighbours under a sort
    const rows =
      range.focus === null
        ? this.sheet.api.selectedRows().sort((a, b) => a - b)
        : [];
    const anchor =
      range.focus === null
        ? { column: range.columns[0], row: rows[0] }
        : { column: pin!.column!, row: pin!.row! };
    const focus =
      range.focus === null
        ? { column: range.columns[1], row: rows[rows.length - 1] }
        : range.focus;
    return {
      sheet: this.sheet.index,
      ranges: [{ anchor, focus }],
      editing: this.overlay.isOpen(),
    };
  }

  /// Where @p selection shows: its focus cell outlined, dashed until its
  /// owner has the editor open, and a range wider than that cell tinted.
  resolveSelection(selection: CellSelection): ShownSelection {
    const boxes: OutlineBox[] = [];
    selection.ranges.forEach((range) => {
      const focus = range.focus;
      boxes.push({
        rect: () => {
          return this.sheet.api.rectOf(
            [focus.column, focus.column],
            [focus.row, focus.row],
          );
        },
        dashed: !selection.editing,
      });
      const columns = [range.anchor.column, focus.column].sort(
        (a, b) => a - b,
      ) as [number, number];
      const rows = [range.anchor.row, focus.row].sort((a, b) => a - b) as [
        number,
        number,
      ];
      if (columns[0] !== columns[1] || rows[0] !== rows[1]) {
        boxes.push({
          rect: () => {
            return this.sheet.api.rectOf(columns, rows);
          },
          fill: true,
        });
      }
    });
    const last = selection.ranges[selection.ranges.length - 1];
    const target =
      last === undefined
        ? null
        : this.sheet.api.cellAt(last.focus.column, last.focus.row);
    // a row in a chunk the page has not filled yet; it fills them downwards
    const unfilled =
      last !== undefined &&
      target === null &&
      this.sheet.api.rectOf(
        [last.focus.column, last.focus.column],
        [last.focus.row, last.focus.row],
      ) === null;
    return {
      ranges: [],
      caret: null,
      boxes,
      target: target || this.sheet.table,
      away:
        unfilled && this.sheet.table.getBoundingClientRect().height > 0
          ? "bottom"
          : undefined,
    };
  }
}
