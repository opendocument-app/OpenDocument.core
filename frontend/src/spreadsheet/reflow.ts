// How far the text of a cell runs over the empty cells beside it, measured
// again when a value changes.
import type { SheetCells } from "./cells.ts";
import type { SheetMarkup } from "./markup.ts";

/// What `translate_sheet` states about a cell, and what stops its text.
export interface CellState<Cell = HTMLTableCellElement> {
  cell: Cell;
  blank: boolean;
  sized: boolean;
  nowrap: boolean;
  bound?: Cell | null;
  stopped?: boolean;
}

interface Spill {
  cell: HTMLTableCellElement;
  overflow: string;
  clipPath: string;
}

// Nothing a reader would see, so the cell beside it may spill over it.
function isBlank(cell: Element) {
  return (
    cell.textContent.trim() === "" &&
    cell.querySelector(":not(x-p):not(x-s)") === null
  );
}

// What each cell sees to its right: the next one showing something, or
// the column stating no width that stops the spill before one.
export function findBounds<Cell>(line: CellState<Cell>[]) {
  let bound: Cell | null = null;
  let stopped = false;
  for (let i = line.length - 1; i >= 0; --i) {
    line[i].bound = bound;
    line[i].stopped = stopped;
    if (!line[i].blank) {
      bound = line[i].cell;
      stopped = false;
    } else if (!line[i].sized) {
      bound = null;
      stopped = true;
    }
  }
}

export class SheetReflow {
  private readonly cells: SheetCells;
  // The rows a `reflow` waits on, by label.
  private readonly waiting = new Set<number>();
  // The rows `together` has yet to reflow, null outside of one.
  private reflows: Set<number> | null = null;

  constructor(markup: SheetMarkup, cells: SheetCells) {
    this.cells = cells;
    markup.context.listen(markup.table, "odr-chunk-near", (event) => {
      this.waiting.forEach((row) => {
        const entry = this.cells.rows().get(row);
        if (
          entry === undefined ||
          (event.target as Element).contains(entry.tr)
        ) {
          this.waiting.delete(row);
          if (entry !== undefined) {
            this.reflow(row);
          }
        }
      });
    });
  }

  // The row's cells once each, with what `translate_sheet` states about them:
  // `max-width:0` where the column states a width, which is where it also
  // clips, and `nowrap` where the string may run past the cell.
  private rowState(row: number): CellState[] | null {
    const cells = this.cells.rowCells(row);
    if (cells === null) {
      return null;
    }
    const line: CellState[] = [];
    for (let i = 0; i < cells.length; ++i) {
      if (cells[i] === cells[i - 1]) {
        continue;
      }
      const style = getComputedStyle(cells[i]);
      line.push({
        cell: cells[i],
        blank: isBlank(cells[i]),
        sized: style.maxWidth === "0px",
        // a cell preserves its white space, so the shorthand reads `pre`
        nowrap: (style.textWrapMode || style.whiteSpace) === "nowrap",
      });
    }
    return line;
  }

  // The spill `translate_sheet` measured goes stale the moment a cell fills or
  // empties: its rule again, off the geometry the browser has. Offsets, not
  // rects: blink scales a rect by the body zoom, a `clip-path` is stated under
  // it.
  reflow(row: number) {
    if (this.reflows !== null) {
      this.reflows.add(row);
      return true;
    }
    return this.reflowRows([row]);
  }

  // Runs @p work, which shows many values, with one reflow at its end.
  together(work: () => void) {
    if (this.reflows !== null) {
      work();
      return;
    }
    this.reflows = new Set();
    try {
      work();
    } finally {
      const rows = Array.from(this.reflows);
      this.reflows = null;
      this.reflowRows(rows);
    }
  }

  // Reads every row before it writes one, so the browser lays out once. False
  // where the sheet holds none of them.
  reflowRows(rows: number[]) {
    const spills = rows.map((row) => this.spillsOf(row));
    spills.forEach((row) => {
      (row ?? []).forEach((entry) => {
        entry.cell.style.overflow = entry.overflow;
        entry.cell.style.clipPath = entry.clipPath;
      });
    });
    return spills.some((row) => row !== null);
  }

  // How far each cell of row @p row spills; none for a row that waits, null
  // for one the sheet does not hold.
  private spillsOf(row: number): Spill[] | null {
    // a far chunk has no geometry: its rows wait until it is near
    const at = this.cells.rows().get(row);
    const chunk = at === undefined ? null : at.tr.closest(".odr-chunk");
    // without lazy layout, the rows are in no chunk
    if (chunk !== null && !chunk.classList.contains("odr-chunk-near")) {
      this.waiting.add(row);
      return [];
    }
    const line = this.rowState(row);
    if (line === null) {
      return null;
    }

    findBounds(line);

    return line
      .filter((entry) => entry.sized && entry.nowrap)
      .map((entry) => {
        const spill =
          entry.bound === null
            ? 0
            : entry.bound!.offsetLeft -
              entry.cell.offsetLeft -
              entry.cell.offsetWidth;
        const visible = spill > 0.5 || (entry.bound === null && !entry.stopped);
        return {
          cell: entry.cell,
          overflow: visible ? "visible" : "hidden",
          clipPath: spill > 0.5 ? `inset(0 ${-spill}px 0 0)` : "none",
        };
      });
  }
}
