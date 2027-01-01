// An edit past the content needs a `td`: the columns and rows up to it are
// made as an insert makes them, at the grid's size (`spreadsheet-editing.md`
// decision 14).
import type { CellPosition } from "../../page-api";
import type { MadeCells } from "../odr.ts";
import type { SheetBounds } from "./bounds.ts";
import type { SheetCells } from "./cells.ts";
import type { ColumnEdits } from "./column-edits.ts";
import type { SheetGrid } from "./grid.ts";
import type { RowEdits } from "./row-edits.ts";
import type { CellSelection } from "./selection.ts";

// A jump far out would make a cell for every row and column on the way.
const materializeBudget = 200000;

export class CellMaker {
  private readonly cells: SheetCells;
  private readonly bounds: SheetBounds;
  private readonly grid: SheetGrid;
  private readonly selection: CellSelection;
  private readonly rowEdits: RowEdits;
  private readonly columnEdits: ColumnEdits;

  constructor(
    cells: SheetCells,
    bounds: SheetBounds,
    grid: SheetGrid,
    selection: CellSelection,
    rowEdits: RowEdits,
    columnEdits: ColumnEdits,
  ) {
    this.cells = cells;
    this.bounds = bounds;
    this.grid = grid;
    this.selection = selection;
    this.rowEdits = rowEdits;
    this.columnEdits = columnEdits;
  }

  // What `unmaterialize` takes away again, or null past the budget, a merge
  // or the grid.
  materialize(column: number, row: number): MadeCells | null {
    if (!this.grid.inGrid(column, row)) {
      return null;
    }
    const columns = this.bounds.contentColumns();
    const addColumns = Math.max(0, column - columns + 1);
    const addRows = Math.max(0, row - this.bounds.contentRows + 1);
    const cells =
      addColumns * this.bounds.contentRows + addRows * (columns + addColumns);
    // the file grows no merged cell for a write beside it
    if (
      cells > materializeBudget ||
      this.cells.mergesOver("column", columns).length > 0 ||
      this.cells.mergesOver("row", this.bounds.contentRows).length > 0
    ) {
      return null;
    }
    const made: MadeCells = {
      columnsAt: columns,
      columns: null,
      columnCount: addColumns,
      rowsAt: this.bounds.contentRows,
      rows: null,
      rowCount: addRows,
    };
    if (addColumns > 0) {
      made.columns = this.columnEdits.insertColumns(
        columns,
        addColumns,
        `${this.bounds.cellWidth()}px`,
      );
      if (made.columns === null) {
        return null;
      }
    }
    if (addRows > 0) {
      const added = this.rowEdits.insertRows(made.rowsAt, addRows);
      if (added === null) {
        this.unmaterialize(made);
        return null;
      }
      made.rows = [added];
      added.rows.forEach((tr) => {
        tr.style.height = `${this.bounds.cellHeight()}px`;
      });
    }
    this.grid.mark(null);
    this.grid.layout();
    return made;
  }

  // Takes what `materialize` made away, keeping it for `rematerialize`. A
  // cell pinned there stays pinned, as the empty cell of the grid.
  unmaterialize(made: MadeCells) {
    const at = this.selection.pinnedPosition();
    if (made.rows !== null) {
      made.rows = this.rowEdits.deleteRuns([
        { index: made.rowsAt, count: made.rowCount },
      ]);
    }
    if (made.columns !== null) {
      made.columns = this.columnEdits.deleteColumns(
        made.columnsAt,
        made.columnCount,
      );
    }
    if (at !== null && at.cell !== null && this.selection.pinnedCell === null) {
      this.selection.pinAt(at as CellPosition);
    }
    this.grid.layout();
  }

  rematerialize(made: MadeCells) {
    const at = this.grid.emptyPin;
    if (made.columns !== null) {
      this.columnEdits.restoreColumns(made.columnsAt, made.columns);
    }
    if (made.rows !== null) {
      this.rowEdits.restoreRuns(made.rows);
    }
    if (at !== null && this.cells.cellAt(at.column, at.row) !== null) {
      this.selection.pinAt(at);
    }
    this.grid.layout();
  }
}
