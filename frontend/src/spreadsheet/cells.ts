// The cells of a sheet by position: rows by their labels, merges, and the
// order a sort shows the rows in.
import type { CellPosition } from "../../page-api";
import type { Resized, SelectedCell } from "../odr.ts";
import type { SheetMarkup } from "./markup.ts";
import { placeCells } from "./spans.ts";
import type { Covering, Spanning } from "./spans.ts";

type Axis = "row" | "column";

const SPANS = { row: "rowspan", column: "colspan" };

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
    const element = markup.element;
    this.merged = element.querySelector("td[colspan],td[rowspan]") !== null;

    // the position map is built off the rows the page has, and a chunk that
    // loads later may bring a merge
    markup.context.listen(element, "odr-chunk-filled", (event) => {
      this.index = null;
      this.merged ||=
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
    for (const tr of rows) {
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
    this.index ??= this.build();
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
    return cell ?? null;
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
    return labels?.[place] ?? place;
  }

  // The side of the cell at @p at that a step of @p columns and @p rows leaves
  // it from, which a merged cell has further on.
  farSide(at: CellPosition, columns: number, rows: number): CellPosition {
    const cell = this.cellAt(at.column, at.row);
    return {
      column: at.column + (columns > 0 ? (cell?.colSpan ?? 1) - 1 : 0),
      row: at.row + (rows > 0 ? (cell?.rowSpan ?? 1) - 1 : 0),
    };
  }

  // Where a step from @p at leads, as the sheet shows the rows. A merged cell
  // is left at its far side, unless the step @p widens a selection.
  beside(
    at: CellPosition,
    columns: number,
    rows: number,
    widens = false,
  ): CellPosition {
    const from = widens ? at : this.farSide(at, columns, rows);
    return {
      column: from.column + columns,
      row: rows === 0 ? from.row : this.rowAt(this.placeOf(from.row) + rows),
    };
  }

  // Where a `td` sits, the way an op names it. Null for anything else - a
  // header, a cell of another sheet, one an edit took away.
  positionOf(cell: Element | null): CellPosition | null {
    if (cell?.tagName !== "TD" || !this.markup.element.contains(cell)) {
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
    for (const row of this.indexed().rows.keys()) {
      last = Math.max(last, row);
    }
    return last;
  }

  // A row's cells by position, a covered one answering with the cell covering
  // it. None past the sheet's last row.
  rowCells(row: number): HTMLTableCellElement[] {
    const entry = this.indexed().rows.get(row);
    if (entry === undefined) {
      return [];
    }
    if (this.merged) {
      return entry.cells;
    }
    return Array.from(entry.tr.cells).slice(1);
  }

  /// Every cell in columns @p columns, `[first, last]`, of @p rows once, at the
  /// position an op names it by: a merge answers with its anchor.
  cellsIn(columns: [number, number], rows: number[]) {
    const result: SelectedCell[] = [];
    const seen = new Set<HTMLTableCellElement>();
    rows.forEach((row) => {
      for (let column = columns[0]; column <= columns[1]; ++column) {
        const cell = this.cellAt(column, row);
        if (cell !== null && !seen.has(cell)) {
          seen.add(cell);
          result.push({ cell, ...this.positionOf(cell)! });
        }
      }
    });
    return result;
  }

  /// The merged cells that reach over the edge before row or column @p at.
  mergesOver(axis: Axis, at: number) {
    return this.merges(axis).filter(
      (merge) => merge.start < at && merge.end > at,
    );
  }

  /// The merged cells a delete of @p count rows or columns from @p at on
  /// shrinks; null where it takes the start of one and not all of it.
  mergesLosing(axis: Axis, at: number, count: number): Resized[] | null {
    const end = at + count;
    const merges = this.merges(axis);
    return merges.some(
      (merge) => merge.start >= at && merge.start < end && merge.end > end,
    )
      ? null
      : merges
          .filter((merge) => merge.start < at && merge.end > at)
          .map((merge) => ({
            cell: merge.cell,
            by: Math.min(merge.end, end) - at,
          }));
  }

  /// Resizes each of @p merges, @p sign times what it states.
  resize(axis: Axis, merges: Resized[], sign: 1 | -1) {
    const name = SPANS[axis];
    for (const merge of merges) {
      const cell = merge.cell;
      const span = Number(cell.getAttribute(name) ?? 1) + sign * merge.by;
      if (span > 1) {
        cell.setAttribute(name, String(span));
      } else {
        cell.removeAttribute(name);
      }
    }
  }

  // The cells merged along @p axis, and the rows or columns each is over.
  private merges(axis: Axis) {
    if (!this.merged) {
      return [];
    }
    const name = SPANS[axis];
    const cells = this.markup.element.querySelectorAll<HTMLTableCellElement>(
      `td[${name}]`,
    );
    return Array.from(cells, (cell) => {
      const position = this.positionOf(cell)!;
      const start = position[axis];
      return {
        cell,
        position,
        start,
        end: start + Number(cell.getAttribute(name)),
      };
    });
  }
}
