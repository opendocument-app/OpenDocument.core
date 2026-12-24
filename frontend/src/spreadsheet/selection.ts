// What is pinned in a sheet, and the selection it spans with the focus.
import type { CellPosition, PinnedCell } from "../../page-api";
import type { SelectedCell, SheetSelection } from "../odr.ts";
import { rowOf } from "./cells.ts";
import type { SheetCells } from "./cells.ts";
import type { SheetGrid } from "./grid.ts";
import type { SheetMarkup } from "./markup.ts";
import type { RaisedCell } from "./raised.ts";
import type { ColumnWash } from "./wash.ts";

export class CellSelection {
  private readonly markup: SheetMarkup;
  private readonly cells: SheetCells;
  private readonly raised: RaisedCell;
  private readonly wash: ColumnWash;
  private readonly grid: SheetGrid;
  private readonly activate: () => void;
  pinnedCell: HTMLTableCellElement | null = null;
  // The corner a gesture moved, the pin being the other; null while the
  // selection is the pin alone.
  focus: CellPosition | null = null;
  private pinnedRow: HTMLTableRowElement | null = null;
  private selected: HTMLTableCellElement[] = [];

  constructor(
    markup: SheetMarkup,
    cells: SheetCells,
    raised: RaisedCell,
    wash: ColumnWash,
    grid: SheetGrid,
    activate: () => void,
  ) {
    this.markup = markup;
    this.cells = cells;
    this.raised = raised;
    this.wash = wash;
    this.grid = grid;
    this.activate = activate;
    markup.context.own(() => this.pin(-1, null, null));
  }

  pin(
    column: number,
    row: HTMLTableRowElement | null,
    cell: HTMLTableCellElement | null,
  ) {
    this.raised.lower();
    this.focus = null;
    this.grid.mark(null);
    if (this.pinnedRow !== null) {
      this.pinnedRow.classList.remove("odr-sheet-pinned");
    }
    if (this.pinnedCell !== null) {
      this.pinnedCell.classList.remove("odr-sheet-pinned-cell");
    }

    this.wash.pinnedColumn = column;
    this.pinnedRow = row;
    this.pinnedCell = cell;
    if (cell !== null) {
      this.activate();
    }

    if (this.pinnedRow !== null) {
      this.pinnedRow.classList.add("odr-sheet-pinned");
    }
    if (this.pinnedCell !== null) {
      this.pinnedCell.classList.add("odr-sheet-pinned-cell");
      this.raised.raise(this.pinnedCell);
    }
    this.wash.paint();
    this.paintSelection();
  }

  // The rectangle the pin and the focus span, a header's row or column across
  // the rendered extent, null where nothing is pinned. `rows` are the first
  // and the last one shown, which `selectedRows` lists.
  selectionOf(): SheetSelection | null {
    const at = this.pinnedPosition();
    if (at === null) {
      return null;
    }
    if (at.column === null && at.row === null) {
      return null;
    }
    if (at.row === null) {
      return {
        columns: [at.column!, at.column!],
        rows: [this.cells.rowAt(0), this.cells.rowAt(this.cells.lastRow())],
        focus: null,
      };
    }
    if (at.column === null) {
      return {
        columns: [0, this.markup.lastColumn()],
        rows: [at.row, at.row],
        focus: null,
      };
    }
    const to = this.focus === null ? (at as CellPosition) : this.focus;
    const above = this.cells.placeOf(at.row) <= this.cells.placeOf(to.row);
    return {
      columns: [Math.min(at.column, to.column), Math.max(at.column, to.column)],
      rows: above ? [at.row, to.row] : [to.row, at.row],
      focus: { column: to.column, row: to.row },
    };
  }

  // The rows of the selection, in the order the sheet shows them.
  selectedRows() {
    const range = this.selectionOf();
    const result: number[] = [];
    if (range !== null) {
      const last = this.cells.placeOf(range.rows[1]);
      for (
        let place = this.cells.placeOf(range.rows[0]);
        place <= last;
        ++place
      ) {
        result.push(this.cells.rowAt(place));
      }
    }
    return result;
  }

  // Every cell of the selection once, at the position an op names it by: a
  // merge answers with its anchor.
  selectedCells() {
    const range = this.selectionOf();
    const result: SelectedCell[] = [];
    if (range === null) {
      return result;
    }
    const seen = new Set<HTMLTableCellElement>();
    this.selectedRows().forEach((row) => {
      for (
        let column = range.columns[0];
        column <= range.columns[1];
        ++column
      ) {
        const cell = this.cells.cellAt(column, row);
        if (cell === null || seen.has(cell)) {
          continue;
        }
        seen.add(cell);
        const position = this.cells.positionOf(cell)!;
        result.push({ cell, column: position.column, row: position.row });
      }
    });
    return result;
  }

  // The pin's outline marks a single cell, so only a wider selection is washed.
  paintSelection() {
    for (let i = 0; i < this.selected.length; ++i) {
      this.selected[i].classList.remove("odr-sheet-selected");
    }
    this.selected = [];
    const cells = this.selectedCells();
    if (cells.length > 1) {
      for (let j = 0; j < cells.length; ++j) {
        cells[j].cell.classList.add("odr-sheet-selected");
        this.selected.push(cells[j].cell);
      }
    }
    this.markup.table.dispatchEvent(new CustomEvent("odr-sheet-select"));
  }

  // Moves the focus to @p position, the pin staying where it is. False where
  // no cell is pinned or the sheet holds none there.
  select(position: CellPosition) {
    const at = this.pinnedPosition();
    if (at === null || at.column === null || at.row === null) {
      return false;
    }
    if (this.cells.cellAt(position.column, position.row) === null) {
      return false;
    }
    if (
      this.focus !== null &&
      this.focus.column === position.column &&
      this.focus.row === position.row
    ) {
      return true;
    }
    this.focus = { column: position.column, row: position.row };
    this.paintSelection();
    return true;
  }

  // What is pinned: a cell, or a whole column or row where a header is, the
  // axis that header does not name being null. Null where nothing is pinned.
  pinnedPosition(): PinnedCell | null {
    if (this.pinnedCell === null) {
      return this.grid.emptyPin === null
        ? null
        : {
            column: this.grid.emptyPin.column,
            row: this.grid.emptyPin.row,
            cell: null,
          };
    }
    const position = this.cells.positionOf(this.pinnedCell);
    if (position !== null) {
      return {
        column: position.column,
        row: position.row,
        cell: this.pinnedCell,
      };
    }
    return {
      column: this.pinnedCell.classList.contains("odr-sheet-column-header")
        ? this.pinnedCell.cellIndex - 1
        : null,
      row: this.pinnedRow === null ? null : rowOf(this.pinnedRow),
      cell: this.pinnedCell,
    };
  }

  // Pins the cell at a position, as a click on it does; null clears the pin.
  // False where the sheet holds no such cell.
  pinAt(position: CellPosition | null) {
    if (position === null) {
      this.pin(-1, null, null);
      return true;
    }
    const cell = this.cells.cellAt(position.column, position.row);
    if (cell === null) {
      if (!this.grid.inGrid(position.column, position.row)) {
        return false;
      }
      this.grid.hold(position.column, position.row);
      this.pin(-1, null, null);
      this.grid.mark({ column: position.column, row: position.row });
      this.activate();
      return true;
    }
    this.pin(
      this.wash.rulerColumn(cell),
      cell.parentElement as HTMLTableRowElement,
      cell,
    );
    return true;
  }

  /// Drops the pin where its row went, after rows went in or out.
  rowsChanged() {
    if (
      this.pinnedRow !== null &&
      !this.markup.table.contains(this.pinnedRow)
    ) {
      this.pin(-1, null, null);
    } else {
      this.paintSelection();
    }
  }

  /// Drops the pin where its column went, and washes the column where it
  /// moved, after columns went in or out.
  columnsChanged() {
    if (
      this.pinnedCell !== null &&
      !this.markup.table.contains(this.pinnedCell)
    ) {
      this.pin(-1, null, null);
      return;
    }
    if (this.wash.pinnedColumn >= 0) {
      this.wash.pinnedColumn = this.wash.rulerColumn(this.pinnedCell);
    }
    this.wash.paint();
    this.paintSelection();
  }

  // Goes to a cell, the empty grid included: it grows to hold it, pins it and
  // scrolls it into view. False for a position the grid does not reach.
  goToCell(column: number, row: number) {
    if (!this.pinAt({ column, row })) {
      return false;
    }
    this.grid.reveal(column, row);
    return true;
  }
}
