// Columns put into a sheet and taken out of it.
import type { ColumnSlice } from "../odr.ts";
import type { SheetCells } from "./cells.ts";
import type { SheetGrid } from "./grid.ts";
import type { SheetMarkup } from "./markup.ts";
import { columnName } from "./notation.ts";
import type { RaisedCell } from "./raised.ts";
import type { CellSelection } from "./selection.ts";
import { addSortControl } from "./sorting.ts";
import type { SheetSorting } from "./sorting.ts";

export class ColumnEdits {
  private readonly markup: SheetMarkup;
  private readonly cells: SheetCells;
  private readonly raised: RaisedCell;
  private readonly grid: SheetGrid;
  private readonly selection: CellSelection;
  private readonly sorting: SheetSorting;

  constructor(
    markup: SheetMarkup,
    cells: SheetCells,
    raised: RaisedCell,
    grid: SheetGrid,
    selection: CellSelection,
    sorting: SheetSorting,
  ) {
    this.markup = markup;
    this.cells = cells;
    this.raised = raised;
    this.grid = grid;
    this.selection = selection;
    this.sorting = sorting;
  }

  // States every column's letters again, and moves what a sort and the pin
  // hold by the place of a header, after @p count columns from @p column on
  // went in or out.
  private columnsChanged(column: number, count: number, inserted: boolean) {
    this.cells.invalidate();
    this.grid.refresh();
    this.markup.columnHeaders().forEach((header, at) => {
      let letters = header.firstChild;
      if (letters === null || letters.nodeType !== Node.TEXT_NODE) {
        letters = header.insertBefore(
          document.createTextNode(""),
          header.firstChild,
        );
      }
      letters.nodeValue = columnName(at);
      const control = header.querySelector(".odr-sheet-sort");
      if (control !== null) {
        control.setAttribute("title", `sort by column ${columnName(at)}`);
      }
    });
    this.sorting.columnsChanged(column, count, inserted);
    this.selection.columnsChanged();
  }

  // Puts a `<col>` of each of the widths of @p slice into every table, and
  // its headers and cells in at @p column: a cell goes before the first one
  // of its row at or right of the column.
  restoreColumns(column: number, slice: ColumnSlice) {
    this.raised.lower();
    [this.markup.head]
      .concat(Array.from(this.markup.chunks))
      .forEach((part) => {
        const cols = part.querySelectorAll("col");
        const nextCol = cols[column + 1] || null;
        slice.widths.forEach((width) => {
          const col = document.createElement("col");
          col.style.width = width;
          cols[0].parentNode!.insertBefore(
            col,
            nextCol === null ? cols[cols.length - 1].nextSibling : nextCol,
          );
        });
      });
    slice.widths.forEach((width) => {
      this.markup.widen(parseFloat(width));
    });
    const nextHeader = this.markup.columnHeaders()[column] || null;
    const places = slice.cells.map((entry) => {
      let next: HTMLTableCellElement | null = null;
      for (let i = 1; i < entry.tr.cells.length && next === null; ++i) {
        const at = this.cells.positionOf(entry.tr.cells[i]);
        if (at !== null && at.column >= column) {
          next = entry.tr.cells[i];
        }
      }
      return next;
    });
    slice.headers.forEach((header) => {
      this.markup.headerRow.insertBefore(header, nextHeader);
    });
    slice.cells.forEach((entry, i) => {
      entry.tds.forEach((td) => {
        entry.tr.insertBefore(td, places[i]);
      });
    });
    this.columnsChanged(column, slice.headers.length, true);
  }

  // @p count empty columns from @p column on, the columns right of it moved
  // on. A new column is as wide as Excel's default one, because every table
  // of the sheet has to state it, and its cells have no style. Null where the
  // edge would cut a merge, or lies past the rendered columns.
  insertColumns(
    column: number,
    count: number,
    width?: string,
  ): ColumnSlice | null {
    if (
      column > this.markup.lastColumn() + 1 ||
      this.cells.colspanReaches(column)
    ) {
      return null;
    }
    const slice: ColumnSlice = { widths: [], headers: [], cells: [] };
    for (let i = 0; i < count; ++i) {
      slice.widths.push(width === undefined ? "64px" : width);
      const header = document.createElement("th");
      header.className = "odr-sheet-column-header";
      if (!this.cells.merged) {
        addSortControl(this.markup.context, header);
      }
      slice.headers.push(header);
    }
    const rows = this.markup.bodyRows();
    for (let r = 0; r < rows.length; ++r) {
      const tds: HTMLTableCellElement[] = [];
      for (let j = 0; j < count; ++j) {
        const td = document.createElement("td");
        td.style.cssText = "max-width:0;white-space:nowrap";
        tds.push(td);
      }
      slice.cells.push({ tr: rows[r], tds });
    }
    this.restoreColumns(column, slice);
    return slice;
  }

  // Takes the columns from @p column on away, @p count of them at most, and
  // moves the columns right of them back. What was taken, for
  // `restoreColumns`; null where an edge would cut a merge.
  deleteColumns(column: number, count: number): ColumnSlice | null {
    if (
      this.cells.colspanReaches(column) ||
      this.cells.colspanReaches(column + count)
    ) {
      return null;
    }
    this.raised.lower();
    const end = Math.min(column + count, this.markup.lastColumn() + 1);
    const headers = this.markup.columnHeaders();
    const slice: ColumnSlice = { widths: [], headers: [], cells: [] };
    const headCols = this.markup.head.querySelectorAll("col");
    for (let at = column; at < end; ++at) {
      let width = getComputedStyle(headCols[at + 1]).width;
      if (parseFloat(width) === 0) {
        const style = getComputedStyle(headers[at]);
        width = `${
          parseFloat(style.width) +
          parseFloat(style.paddingLeft) +
          parseFloat(style.paddingRight)
        }px`;
      }
      slice.widths.push(width);
      slice.headers.push(headers[at]);
    }
    [this.markup.head]
      .concat(Array.from(this.markup.chunks))
      .forEach((part) => {
        const cols = part.querySelectorAll("col");
        for (let c = end; c > column; --c) {
          cols[c].remove();
        }
      });
    slice.widths.forEach((width) => {
      this.markup.widen(-parseFloat(width));
    });
    const rows = this.markup.bodyRows();
    for (let r = 0; r < rows.length; ++r) {
      const tr = rows[r];
      const tds: HTMLTableCellElement[] = [];
      for (let i = 1; i < tr.cells.length; ++i) {
        const position = this.cells.positionOf(tr.cells[i]);
        if (
          position !== null &&
          position.column >= column &&
          position.column < end
        ) {
          tds.push(tr.cells[i]);
        }
      }
      slice.cells.push({ tr, tds });
    }
    slice.headers.forEach((node) => {
      node.remove();
    });
    slice.cells.forEach((entry) => {
      entry.tds.forEach((td) => {
        td.remove();
      });
    });
    this.columnsChanged(column, end - column, false);
    return slice;
  }
}
