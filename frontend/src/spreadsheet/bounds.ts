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
  // the extent of the whole sheet as the page states it, where that shows less
  private readonly statedCut: [number, number] | null;
  private readonly statedRows: number;
  private readonly statedColumns: number;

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
    this.statedCut = cutAt;
    this.statedRows = extent === null ? 0 : extent[1];
    this.statedColumns = this.contentColumns();
    this.contentRows = this.statedRows;
    markup.context.own(() => this.restate());
  }

  /// @p stated with the columns and rows the edits added.
  private edited(stated: [number, number]): SheetExtent {
    return {
      columns: stated[0] + this.contentColumns() - this.statedColumns,
      rows: stated[1] + this.contentRows - this.statedRows,
    };
  }

  /// States what the edits added, which stays in the document.
  private restate() {
    ["data-odr-sheet-extent", "data-odr-cut"].forEach((name) => {
      const stated = this.pairOf(name);
      if (stated !== null) {
        const edited = this.edited(stated);
        this.markup.element.setAttribute(
          name,
          `${edited.columns},${edited.rows}`,
        );
      }
    });
  }

  /// The extent of the whole sheet, null where the page shows all of it.
  cutExtent(): SheetExtent | null {
    return this.statedCut === null ? null : this.edited(this.statedCut);
  }

  private pairOf(name: string): [number, number] | null {
    const value = this.markup.element.getAttribute(name);
    if (value === null) {
      return null;
    }
    const parts = value.split(",").map(Number);
    return parts.length === 2 && parts.every(isFinite)
      ? (parts as [number, number])
      : null;
  }

  /// Whether the format's grid holds @p count rows.
  holdsRows(count: number) {
    return this.maximum === null || count <= this.maximum[1];
  }

  /// Whether the format's grid holds @p count columns.
  holdsColumns(count: number) {
    return this.maximum === null || count <= this.maximum[0];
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
