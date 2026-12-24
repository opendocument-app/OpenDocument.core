// Where the rows and columns of a sheet lie, in its own pixels and on screen.
import type { SheetBounds } from "./bounds.ts";
import type { SheetCells } from "./cells.ts";
import type { SheetMarkup } from "./markup.ts";

/// The two ends of a row or a column on screen.
export interface Edges {
  start: number;
  end: number;
}

export class SheetGeometry {
  private readonly markup: SheetMarkup;
  private readonly cells: SheetCells;
  private readonly bounds: SheetBounds;

  constructor(markup: SheetMarkup, cells: SheetCells, bounds: SheetBounds) {
    this.markup = markup;
    this.cells = cells;
    this.bounds = bounds;
  }

  // The right edge of the last column, in the sheet's own pixels.
  contentWidth() {
    const headers = this.markup.columnHeaders();
    const last = headers[headers.length - 1];
    return last === undefined
      ? this.markup.head.offsetWidth
      : last.offsetLeft + last.offsetWidth;
  }

  gutterWidth() {
    return this.markup.headerRow.cells[0].offsetWidth;
  }

  // Calls @p visit with each row of the content between @p top and @p bottom
  // and the row's top. Only the chunks there are read: a far chunk's rows
  // are not laid out, and asking for their geometry would lay them out.
  rowsBetween(
    top: number,
    bottom: number,
    visit: (tr: HTMLTableRowElement, top: number) => void,
  ) {
    for (let i = 0; i < this.markup.chunks.length; ++i) {
      const chunkTop = this.markup.chunks[i].offsetTop;
      if (chunkTop + this.markup.chunks[i].offsetHeight <= top) {
        continue;
      }
      if (chunkTop > bottom) {
        return;
      }
      const rows =
        this.markup.chunks[i].querySelectorAll<HTMLTableRowElement>(
          ":scope>tbody>tr",
        );
      for (let j = 0; j < rows.length; ++j) {
        const y = chunkTop + rows[j].offsetTop;
        if (y > bottom) {
          return;
        }
        if (y + rows[j].offsetHeight > top) {
          visit(rows[j], y);
        }
      }
    }
  }

  // Where the sheet is in view, in its own pixels: a zoom on the body scales
  // both the rect and the scroll, so the ratio of the two takes it out.
  view() {
    const port = this.markup.context.port;
    const box = this.markup.table.getBoundingClientRect();
    let factor =
      this.markup.table.offsetWidth > 0
        ? box.width / this.markup.table.offsetWidth
        : 1;
    if (!(factor > 0)) {
      factor = 1;
    }
    return {
      left: (port.left - box.left) / factor,
      top: (port.top - box.top) / factor,
      right: (port.right - box.left) / factor,
      bottom: (port.bottom - box.top) / factor,
      factor,
      box,
    };
  }

  // The top of the first row past the content.
  belowTop() {
    return this.markup.below!.offsetTop;
  }

  // The top and height of row @p row, in the sheet's own pixels; null for a
  // row the page has not laid out.
  rowBox(row: number) {
    if (row >= this.bounds.contentRows) {
      return {
        top:
          this.belowTop() +
          (row - this.bounds.contentRows) * this.bounds.cellHeight(),
        height: this.bounds.cellHeight(),
      };
    }
    const entry = this.cells.rows().get(row);
    if (entry === undefined) {
      return null;
    }
    return {
      top:
        entry.tr.offsetTop + (entry.tr.offsetParent as HTMLElement).offsetTop,
      height: entry.tr.offsetHeight,
    };
  }

  columnBox(column: number) {
    const columns = this.bounds.contentColumns();
    if (column >= columns) {
      return {
        left:
          this.contentWidth() + (column - columns) * this.bounds.cellWidth(),
        width: this.bounds.cellWidth(),
      };
    }
    const header = this.markup.headerRow.cells[column + 1];
    return { left: header.offsetLeft, width: header.offsetWidth };
  }

  /// Where column @p column starts and ends on screen: its cell in row
  /// @p row, where no merge spans it, else its header; past the last one by
  /// the grid's cell width.
  columnEdges(column: number, row: number): Edges {
    const columns = this.bounds.contentColumns();
    if (column < columns) {
      const cell = this.cells.merged ? null : this.cells.cellAt(column, row);
      const rect = (
        cell || this.markup.headerRow.cells[column + 1]
      ).getBoundingClientRect();
      return { start: rect.left, end: rect.right };
    }
    const last = this.markup.headerRow.cells[columns].getBoundingClientRect();
    const width = this.bounds.cellWidth() * this.view().factor;
    const start = last.right + (column - columns) * width;
    return { start, end: start + width };
  }

  /// Where row @p row starts and ends on screen; null for a row the page
  /// has not laid out.
  rowEdges(row: number): Edges | null {
    const entry = this.cells.rows().get(row);
    if (entry !== undefined) {
      const rect = entry.tr.getBoundingClientRect();
      return { start: rect.top, end: rect.bottom };
    }
    if (this.markup.below === null || row < this.bounds.contentRows) {
      return null;
    }
    const box = this.rowBox(row)!;
    const shown = this.view();
    const top = shown.box.top + box.top * shown.factor;
    return { start: top, end: top + box.height * shown.factor };
  }
}
