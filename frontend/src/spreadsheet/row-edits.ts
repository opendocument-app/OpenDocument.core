// Rows put into a sheet and taken out of it.
import type { Resized, RowRun, TakenRows } from "../odr.ts";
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
    for (const row of rows) {
      const label = rowOf(row);
      const moved = move(label);
      if (moved !== label) {
        row.cells[0].textContent = String(moved + 1);
      }
    }
    this.cells.invalidate();
  }

  /// @p runs went in or out.
  private changed(runs: TakenRows[]) {
    this.cells.invalidate();
    runs.forEach((run) => {
      run.merges.forEach((merge) => {
        this.fitText(merge.cell);
      });
    });
    this.grid.refresh();
    this.selection.rowsChanged();
  }

  // Lets the text of a merged cell be as high as its rows state, which the
  // renderer limits it to.
  private fitText(cell: HTMLTableCellElement) {
    const name = "--odr-text-max-height";
    if (getComputedStyle(cell).getPropertyValue(name) === "") {
      return;
    }
    const shown = this.cells.rows();
    const first = this.cells.positionOf(cell)!.row;
    let height = 0;
    for (let i = 0; i < Number(cell.getAttribute("rowspan") ?? 1); ++i) {
      const row = shown.get(first + i)?.tr.cells[0];
      height += row ? parseFloat(getComputedStyle(row).maxHeight) : NaN;
    }
    cell.style.setProperty(name, isNaN(height) ? "none" : `${height}px`);
  }

  // Puts the rows of each of @p runs in at its index, the last run first as
  // `deleteRuns` answers them: where the row the label names is shown, or
  // after the one before it. Those two stand apart under a sort, where
  // @p after picks the one before.
  restoreRuns(runs: TakenRows[], after?: boolean) {
    this.raised.lower();
    runs.forEach((run) => {
      this.cells.resize("row", run.merges, 1);
    });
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
    this.changed(runs);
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

  // Inserts @p count unstyled rows at @p row, which a merged cell around it
  // grows over. Null past the rendered rows, or where a merged cell would
  // leave the grid.
  insertRows(row: number, count: number, after?: boolean): TakenRows | null {
    const over = this.cells.mergesOver("row", row);
    if (
      row > this.cells.lastRow() + 1 ||
      over.some((merge) => !this.bounds.holdsRows(merge.end + count))
    ) {
      return null;
    }
    const covered = new Set<number>();
    for (const merge of over) {
      const columns = Number(merge.cell.getAttribute("colspan") ?? 1);
      for (let i = 0; i < columns; ++i) {
        covered.add(merge.position.column + i);
      }
    }
    const cols = this.markup.head.querySelectorAll("col");
    const rows: HTMLTableRowElement[] = [];
    for (let i = 0; i < count; ++i) {
      const tr = document.createElement("tr");
      const th = document.createElement("th");
      th.className = "odr-sheet-row-header";
      tr.appendChild(th);
      for (let column = 0; column <= this.markup.lastColumn(); ++column) {
        if (covered.has(column)) {
          continue;
        }
        const td = document.createElement("td");
        const width = cols[column + 1];
        td.style.cssText = `${
          width !== undefined && width.style.width !== "" ? "max-width:0;" : ""
        }white-space:nowrap`;
        tr.appendChild(td);
      }
      rows.push(tr);
    }
    const merges = over.map((merge) => ({ cell: merge.cell, by: count }));
    const made = { index: row, rows, merges };
    this.restoreRuns([made], after);
    return made;
  }

  // Takes @p runs of rows away, the last one first, and moves the rows below
  // up. The runs with their `rows`, for `restoreRuns`; null where that
  // takes the start of a merged cell and not all of it.
  deleteRuns(runs: RowRun[]): TakenRows[] | null {
    const merges: Resized[][] = [];
    for (const run of runs) {
      const losing = this.cells.mergesLosing("row", run.index, run.count);
      if (losing === null) {
        return null;
      }
      merges.push(losing);
    }
    this.raised.lower();
    const shown = this.cells.rows();
    const taken = runs.map((run, i) => {
      const rows: HTMLTableRowElement[] = [];
      for (let at = run.index; at < run.index + run.count; ++at) {
        const entry = shown.get(at);
        if (entry !== undefined) {
          rows.push(entry.tr);
        }
      }
      return { index: run.index, rows, merges: merges[i] };
    });
    taken.forEach((run) => {
      this.cells.resize("row", run.merges, -1);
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
    this.changed(taken);
    return taken;
  }
}
