// Rows put into a sheet and taken out of it.
import type { RowRun, TakenRows } from "../odr.ts";
import type { SheetBounds } from "./bounds.ts";
import { rowOf } from "./cells.ts";
import type { RowEntry, SheetCells } from "./cells.ts";
import type { SheetGrid } from "./grid.ts";
import type { SheetMarkup } from "./markup.ts";
import type { RaisedCell } from "./raised.ts";
import type { CellSelection } from "./selection.ts";

export class RowEdits {
  private readonly markup: SheetMarkup;
  private readonly cells: SheetCells;
  private readonly bounds: SheetBounds;
  private readonly raised: RaisedCell;
  private readonly grid: SheetGrid;
  private readonly selection: CellSelection;

  constructor(
    markup: SheetMarkup,
    cells: SheetCells,
    bounds: SheetBounds,
    raised: RaisedCell,
    grid: SheetGrid,
    selection: CellSelection,
  ) {
    this.markup = markup;
    this.cells = cells;
    this.bounds = bounds;
    this.raised = raised;
    this.grid = grid;
    this.selection = selection;
  }

  // Labels every row again, @p move answering where one goes.
  private relabel(move: (label: number) => number) {
    const rows = this.markup.bodyRows();
    for (let i = 0; i < rows.length; ++i) {
      const label = rowOf(rows[i]);
      const moved = move(label);
      if (moved !== label) {
        rows[i].cells[0].textContent = String(moved + 1);
      }
    }
    this.cells.invalidate();
  }

  private changed() {
    this.cells.invalidate();
    this.grid.refresh();
    this.selection.rowsChanged();
  }

  // Puts the rows of each of @p runs in at its index, the last run first as
  // `deleteRuns` answers them: where the row the label names is shown, or
  // after the one before it. Those two stand apart under a sort, where
  // @p after picks the one before.
  restoreRuns(runs: TakenRows[], after?: boolean) {
    this.raised.lower();
    runs = runs.slice().reverse();
    this.relabel((label) => {
      runs.forEach((run) => {
        if (label >= run.index) {
          label += run.rows.length;
        }
      });
      return label;
    });
    const shown = this.cells.rows();
    const sorted = this.cells.sortedLabels() !== null;
    runs.forEach((run) => {
      this.bounds.contentRows += run.rows.length;
      this.putIn(run.index, run.rows, shown, sorted, after);
    });
    this.changed();
  }

  restoreRows(row: number, rows: HTMLTableRowElement[], after?: boolean) {
    this.restoreRuns([{ index: row, rows }], after);
  }

  private putIn(
    row: number,
    rows: HTMLTableRowElement[],
    shown: Map<number, RowEntry>,
    sorted: boolean,
    after?: boolean,
  ) {
    let at = shown.get(row + rows.length);
    // under a sort, what goes past the last row shows last too
    let before: Pick<RowEntry, "tr"> | undefined =
      at === undefined && after !== true && sorted
        ? undefined
        : shown.get(row - 1);
    if (after === true && before !== undefined) {
      at = undefined;
    }
    for (let i = 0; i < rows.length; ++i) {
      rows[i].cells[0].textContent = String(row + i + 1);
      if (at !== undefined) {
        at.tr.parentNode!.insertBefore(rows[i], at.tr);
      } else if (before !== undefined) {
        before.tr.parentNode!.insertBefore(rows[i], before.tr.nextSibling);
        before = { tr: rows[i] };
      } else {
        this.markup.lastBody().appendChild(rows[i]);
      }
    }
  }

  // Inserts @p count unstyled rows at @p row. Returns null if the edit cuts a
  // merge or lies past the rendered rows.
  insertRows(row: number, count: number, after?: boolean) {
    if (row > this.cells.lastRow() + 1 || this.cells.spanReaches(row)) {
      return null;
    }
    const cols = this.markup.head.querySelectorAll("col");
    const rows: HTMLTableRowElement[] = [];
    for (let i = 0; i < count; ++i) {
      const tr = document.createElement("tr");
      const th = document.createElement("th");
      th.className = "odr-sheet-row-header";
      tr.appendChild(th);
      for (let column = 0; column <= this.markup.lastColumn(); ++column) {
        const td = document.createElement("td");
        const width = cols[column + 1];
        td.style.cssText = `${
          width !== undefined && width.style.width !== "" ? "max-width:0;" : ""
        }white-space:nowrap`;
        tr.appendChild(td);
      }
      rows.push(tr);
    }
    this.restoreRows(row, rows, after);
    return rows;
  }

  // Takes @p runs of rows away, the last one first, and moves the rows below
  // up. The runs with their `rows`, for `restoreRuns`; null where an edge
  // would cut a merge.
  deleteRuns(runs: RowRun[]): TakenRows[] | null {
    const cuts = runs.some(
      (run) =>
        this.cells.spanReaches(run.index) ||
        this.cells.spanReaches(run.index + run.count),
    );
    if (cuts) {
      return null;
    }
    this.raised.lower();
    const shown = this.cells.rows();
    const taken = runs.map((run) => {
      const rows: HTMLTableRowElement[] = [];
      for (let at = run.index; at < run.index + run.count; ++at) {
        const entry = shown.get(at);
        if (entry !== undefined) {
          rows.push(entry.tr);
        }
      }
      return { index: run.index, rows };
    });
    taken.forEach((run) => {
      this.bounds.contentRows -= run.rows.length;
      run.rows.forEach((tr) => {
        tr.remove();
      });
    });
    this.markup.dropEmptyChunks();
    this.relabel((label) => {
      runs.forEach((run) => {
        if (label >= run.index + run.count) {
          label -= run.count;
        }
      });
      return label;
    });
    this.changed();
    return taken;
  }

  deleteRows(row: number, count: number) {
    const taken = this.deleteRuns([{ index: row, count }]);
    return taken === null ? null : taken[0].rows;
  }
}
