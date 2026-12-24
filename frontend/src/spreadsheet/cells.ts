// The cells of a sheet by position: rows by their labels, merges, and the
// order a sort shows the rows in.
import type { CellPosition } from "../../page-api";
import type { SheetMarkup } from "./markup.ts";
import { placeCells } from "./spans.ts";
import type { Covering, Spanning } from "./spans.ts";

/// A row, and where the sheet merges its cells by column.
export interface RowEntry {
  tr: HTMLTableRowElement;
  cells: HTMLTableCellElement[];
}

interface SheetIndex {
  rows: Map<number, RowEntry>;
  positions: Map<Element, CellPosition>;
  /// The labels as a sort shows them, null while they are in order.
  sorted?: number[] | null;
}

// The gutter's label, which names the row wherever a sort has put it.
export function rowOf(tr: HTMLTableRowElement) {
  return Number(tr.cells[0].textContent) - 1;
}

function spanningOf(
  cell: HTMLTableCellElement,
): Spanning<HTMLTableCellElement> {
  return {
    cell,
    columns: Number(cell.getAttribute("colspan") || 1),
    rows: Number(cell.getAttribute("rowspan") || 1),
  };
}

export class SheetCells {
  private readonly markup: SheetMarkup;
  /// Whether the sheet merges cells.
  merged: boolean;
  private index: SheetIndex | null = null;

  constructor(markup: SheetMarkup) {
    this.markup = markup;
    const table = markup.table;
    this.merged = table.querySelector("td[colspan],td[rowspan]") !== null;

    // the position map is built off the rows the page has, and a chunk that
    // loads later may bring a merge
    markup.context.listen(table, "odr-chunk-filled", (event) => {
      this.index = null;
      this.merged =
        this.merged ||
        (event.target as Element).querySelector("td[colspan],td[rowspan]") !==
          null;
    });
  }

  /// Reads the positions again, after an edit or a sort moved cells.
  invalidate() {
    this.index = null;
  }

  // A row by its label and, where the sheet merges, its cells by position.
  // Walked once: a merged sheet is offered no sort control, so the rows are
  // still in the file's order here and one pass can carry the rowspans down.
  private build() {
    const index: SheetIndex = { rows: new Map(), positions: new Map() };
    const covered: Covering<HTMLTableCellElement>[] = [];
    const rows = this.markup.bodyRows();
    for (let i = 0; i < rows.length; ++i) {
      const tr = rows[i];
      const row = rowOf(tr);
      if (!this.merged) {
        index.rows.set(row, { tr, cells: [] });
        continue;
      }
      const cells = Array.from(tr.cells).slice(1);
      const placed = placeCells(row, cells.map(spanningOf), covered);
      index.rows.set(row, { tr, cells: placed.line });
      cells.forEach((td, j) => {
        index.positions.set(td, { column: placed.columns[j], row });
      });
    }
    return index;
  }

  private indexed() {
    if (this.index === null) {
      this.index = this.build();
    }
    return this.index;
  }

  /// The rows the page holds, by label.
  rows() {
    return this.indexed().rows;
  }

  // The `td` at a position, or null past the sheet's extent. A position a
  // merge covers answers with the cell covering it, which is the one the file
  // states and an op names.
  cellAt(column: number, row: number): HTMLTableCellElement | null {
    const entry = this.indexed().rows.get(row);
    if (entry === undefined || column < 0) {
      return null;
    }
    const cell = this.merged ? entry.cells[column] : entry.tr.cells[column + 1];
    return cell === undefined ? null : cell;
  }

  // The labels as a sort shows them, null while they stand in the file's order.
  sortedLabels() {
    const index = this.indexed();
    if (index.sorted === undefined) {
      const labels = Array.from(index.rows.keys());
      const inOrder = labels.every(
        (label, place) => place === 0 || labels[place - 1] < label,
      );
      index.sorted = inOrder ? null : labels;
    }
    return index.sorted;
  }

  // Where row @p row shows among the rows, and the row shown at @p place. A
  // row past the content stands where its number says.
  placeOf(row: number) {
    const labels = this.sortedLabels();
    const place = labels === null ? -1 : labels.indexOf(row);
    return place === -1 ? row : place;
  }
  rowAt(place: number) {
    const labels = this.sortedLabels();
    return labels === null || labels[place] === undefined
      ? place
      : labels[place];
  }

  // The row @p by further down than @p row as the sheet shows them.
  rowBeside(row: number, by: number) {
    return this.rowAt(this.placeOf(row) + by);
  }

  // Where a `td` sits, the way an op names it. Null for anything else - a
  // header, a cell of another table, one an edit took away.
  positionOf(cell: Element | null): CellPosition | null {
    if (
      cell === null ||
      cell.tagName !== "TD" ||
      !this.markup.table.contains(cell)
    ) {
      return null;
    }
    if (this.merged) {
      const position = this.indexed().positions.get(cell);
      return position === undefined
        ? null
        : { column: position.column, row: position.row };
    }
    return {
      column: (cell as HTMLTableCellElement).cellIndex - 1,
      row: rowOf(cell.parentElement as HTMLTableRowElement),
    };
  }

  lastRow() {
    let last = -1;
    this.indexed().rows.forEach((entry, row) => {
      last = Math.max(last, row);
    });
    return last;
  }

  // A row's cells by position, a covered one answering with the cell covering
  // it. Null past the sheet's last row.
  rowCells(row: number): HTMLTableCellElement[] | null {
    const entry = this.indexed().rows.get(row);
    if (entry === undefined) {
      return null;
    }
    if (this.merged) {
      return entry.cells;
    }
    return Array.from(entry.tr.cells).slice(1);
  }

  // Whether a `rowspan` starting above @p row reaches it, so an edge there
  // would cut a merge.
  spanReaches(row: number) {
    if (!this.merged) {
      return false;
    }
    const cells =
      this.markup.table.querySelectorAll<HTMLTableCellElement>("td[rowspan]");
    for (let i = 0; i < cells.length; ++i) {
      const top = rowOf(cells[i].parentElement as HTMLTableRowElement);
      if (top < row && top + Number(cells[i].getAttribute("rowspan")) > row) {
        return true;
      }
    }
    return false;
  }

  // Whether a `colspan` starting left of @p column reaches it, so an edge
  // there would cut a merge.
  colspanReaches(column: number) {
    const cells = this.markup.table.querySelectorAll("td[colspan]");
    for (let i = 0; i < cells.length; ++i) {
      const left = this.positionOf(cells[i])!.column;
      if (
        left < column &&
        left + Number(cells[i].getAttribute("colspan")) > column
      ) {
        return true;
      }
    }
    return false;
  }
}
