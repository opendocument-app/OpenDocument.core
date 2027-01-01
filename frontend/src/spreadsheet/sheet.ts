// One sheet of the page: puts its parts together, and answers what the page
// and its host ask of it.
import type { Context } from "../lifecycle.ts";
import type { Sheet } from "../odr.ts";
import { SheetBounds } from "./bounds.ts";
import { SheetCells } from "./cells.ts";
import { SheetClipboard } from "./clipboard.ts";
import { ColumnEdits } from "./column-edits.ts";
import { SheetGeometry } from "./geometry.ts";
import { SheetGrid } from "./grid.ts";
import { SheetKeyboard } from "./keyboard.ts";
import { CellMaker } from "./made-cells.ts";
import { SheetMarkup } from "./markup.ts";
import { SheetPointer } from "./pointer.ts";
import { RaisedCell } from "./raised.ts";
import { SheetReflow } from "./reflow.ts";
import { RowEdits } from "./row-edits.ts";
import { CellSelection } from "./selection.ts";
import { SheetSorting } from "./sorting.ts";
import { CellValues } from "./values.ts";
import { ColumnWash } from "./wash.ts";

export class SheetView {
  // What the script beside this one, and a host, ask of the sheet: positions
  // the way an op names them, and the pin. `spreadsheet-editing.md` decision 8.
  readonly api: Sheet;

  /// @p activate is told when the sheet takes the pin. The parts are made in the
  /// order their listeners go on.
  constructor(
    context: Context,
    element: HTMLElement,
    activate: (sheet: Sheet) => void,
  ) {
    const markup = new SheetMarkup(context, element);
    const cells = new SheetCells(markup);
    const wash = new ColumnWash(markup, cells);
    const raised = new RaisedCell();
    const reflow = new SheetReflow(markup, cells);
    const bounds = new SheetBounds(markup, cells);
    const geometry = new SheetGeometry(markup, cells, bounds);
    const grid = new SheetGrid(markup, cells, bounds, geometry);
    const selection = new CellSelection(markup, cells, raised, wash, grid, () =>
      activate(this.api),
    );
    const values = new CellValues(cells, raised, reflow);
    const sorting = new SheetSorting(markup, cells, selection);
    const rowEdits = new RowEdits(
      markup,
      cells,
      bounds,
      raised,
      grid,
      selection,
    );
    const columnEdits = new ColumnEdits(
      markup,
      cells,
      raised,
      grid,
      selection,
      sorting,
    );
    const maker = new CellMaker(
      cells,
      bounds,
      grid,
      selection,
      rowEdits,
      columnEdits,
    );

    this.api = {
      element,
      refresh: () => grid.refresh(),
      cellAt: (column, row) => cells.cellAt(column, row),
      cellsIn: (columns, rows) => cells.cellsIn(columns, rows),
      positionOf: (cell) => cells.positionOf(cell),
      pinned: () => selection.pinnedPosition(),
      pin: (position) => selection.pinAt(position),
      lower: () => raised.lower(),
      valueAt: (column, row) => values.valueAt(column, row),
      shownAt: (column, row) => values.shownAt(column, row),
      formulaAt: (column, row) => values.formulaAt(column, row),
      showValue: (column, row, value) => values.showValue(column, row, value),
      reflowRows: (rows) => reflow.reflowRows(rows),
      together: (work) => reflow.together(work),
      selection: () => selection.range(),
      extendTo: (position) => selection.extendTo(position),
      rectOf: (columns, rows) => grid.rectOf(columns, rows),
      selectedCells: () => selection.selectedCells(),
      selectedRows: () => selection.selectedRows(),
      rowBeside: (row, by) => cells.rowBeside(row, by),
      insertRows: (row, count, after) => rowEdits.insertRows(row, count, after),
      deleteRows: (row, count) => rowEdits.deleteRows(row, count),
      restoreRows: (row, rows, after) => rowEdits.restoreRows(row, rows, after),
      deleteRuns: (runs) => rowEdits.deleteRuns(runs),
      restoreRuns: (runs, after) => rowEdits.restoreRuns(runs, after),
      insertColumns: (column, count, width) =>
        columnEdits.insertColumns(column, count, width),
      deleteColumns: (column, count) =>
        columnEdits.deleteColumns(column, count),
      restoreColumns: (column, slice) =>
        columnEdits.restoreColumns(column, slice),
      setGrid: (enabled) => grid.setGrid(enabled),
      hasGrid: () => grid.on,
      goToCell: (column, row) => selection.goToCell(column, row),
      inGrid: (column, row) => grid.inGrid(column, row),
      extent: () => bounds.contentExtent(),
      cut: () => bounds.cutExtent(),
      materialize: (column, row) => maker.materialize(column, row),
      unmaterialize: (made) => maker.unmaterialize(made),
      rematerialize: (made) => maker.rematerialize(made),
    };

    new SheetPointer(markup, cells, raised, wash, grid, selection);
    new SheetKeyboard(markup, cells, bounds, grid, selection);
    new SheetClipboard(context, cells, selection);
    sorting.offerControls();
  }
}
