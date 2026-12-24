// How far a sheet reaches: the content the page writes, and the format's last
// column and row (`spreadsheet-editing.md`), read off what the renderer states.
import type { SheetExtent } from "../odr.ts";
import type { SheetCells } from "./cells.ts";
import type { SheetMarkup } from "./markup.ts";

export class SheetBounds {
  private readonly markup: SheetMarkup;
  private readonly cells: SheetCells;
  readonly extent: [number, number] | null;
  readonly maximum: [number, number] | null;
  readonly defaultSize: [number, number] | null;
  // past a cut edge the sheet holds what the page does not show
  readonly growsRight: boolean;
  readonly growsDown: boolean;
  contentRows: number;

  constructor(markup: SheetMarkup, cells: SheetCells) {
    this.markup = markup;
    this.cells = cells;
    const extent = this.pairOf("data-odr-sheet-extent");
    const cutAt = this.pairOf("data-odr-cut");
    this.extent = extent;
    this.maximum = this.pairOf("data-odr-sheet-max");
    this.defaultSize = this.pairOf("data-odr-sheet-default-size");
    this.growsRight =
      extent !== null && (cutAt === null || cutAt[0] <= extent[0]);
    this.growsDown =
      extent !== null && (cutAt === null || cutAt[1] <= extent[1]);
    const statedRows = extent === null ? 0 : extent[1];
    this.contentRows = statedRows;
    markup.context.own(() => this.moveRows(this.contentRows - statedRows));
  }

  /// States the @p count rows the edits added, which stay in the document.
  private moveRows(count: number) {
    ["data-odr-sheet-extent", "data-odr-cut"].forEach((name) => {
      const stated = this.pairOf(name);
      if (count !== 0 && stated !== null) {
        this.markup.table.setAttribute(
          name,
          `${stated[0]},${stated[1] + count}`,
        );
      }
    });
  }

  private pairOf(name: string): [number, number] | null {
    const value = this.markup.table.getAttribute(name);
    if (value === null) {
      return null;
    }
    const parts = value.split(",").map(Number);
    return parts.length === 2 && parts.every(isFinite)
      ? (parts as [number, number])
      : null;
  }

  cellWidth() {
    return this.defaultSize![0];
  }

  cellHeight() {
    return this.defaultSize![1];
  }

  contentColumns() {
    return this.markup.lastColumn() + 1;
  }

  // The rows and columns the page writes, the grid past them.
  contentExtent(): SheetExtent {
    return { columns: this.contentColumns(), rows: this.contentRowCount() };
  }

  // A page without the grid states no extent: its rows are the ones it holds.
  contentRowCount() {
    return this.extent === null ? this.cells.lastRow() + 1 : this.contentRows;
  }
}
