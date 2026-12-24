// The empty grid past the content, up to the format's last row and column
// (`spreadsheet-editing.md`): how far it has grown, and the cell pinned in it.
import type { CellPosition } from "../../page-api";
import type { ScreenRect } from "../odr.ts";
import type { SheetBounds } from "./bounds.ts";
import { rowOf } from "./cells.ts";
import type { SheetCells } from "./cells.ts";
import type { SheetGeometry } from "./geometry.ts";
import { GridLayers } from "./grid-layers.ts";
import type { SheetMarkup } from "./markup.ts";

// a browser lays out no element much taller than this
const heightLimit = 15000000;

export class SheetGrid {
  private readonly markup: SheetMarkup;
  private readonly cells: SheetCells;
  private readonly bounds: SheetBounds;
  private readonly geometry: SheetGeometry;
  /// Whether the grid is drawn.
  on = false;
  /// An empty cell pinned, where no `td` is.
  emptyPin: CellPosition | null = null;
  layers: GridLayers | null = null;
  private extraColumns = 0;
  private extraRows = 0;
  private scheduled = false;

  constructor(
    markup: SheetMarkup,
    cells: SheetCells,
    bounds: SheetBounds,
    geometry: SheetGeometry,
  ) {
    this.markup = markup;
    this.cells = cells;
    this.bounds = bounds;
    this.geometry = geometry;
    const refresh = () => this.refresh();
    const context = markup.context;
    context.listen(window, "scroll", refresh, { passive: true });
    context.listen(window, "load", refresh);
    context.listen(window, "resize", refresh);
    context.listen(markup.table, "odr-chunk-filled", refresh);
    this.setGrid(true);
  }

  // Whether the position is an empty cell the grid draws.
  inGrid(column: number, row: number) {
    if (
      !this.on ||
      column < 0 ||
      row < 0 ||
      column !== Math.floor(column) ||
      row !== Math.floor(row)
    ) {
      return false;
    }
    const pastColumns = column >= this.bounds.contentColumns();
    const pastRows = row >= this.bounds.contentRows;
    if (!pastColumns && !pastRows) {
      return false;
    }
    return (
      (!pastColumns ||
        (this.bounds.growsRight && column < this.bounds.maximum![0])) &&
      (!pastRows ||
        (this.bounds.growsDown &&
          row < this.bounds.maximum![1] &&
          this.geometry.belowTop() +
            (row - this.bounds.contentRows + 1) * this.bounds.cellHeight() <=
            heightLimit))
    );
  }

  // Grows the grid to hold the cell at @p column, @p row, which `inGrid`
  // allows.
  hold(column: number, row: number) {
    this.extraColumns = Math.max(
      this.extraColumns,
      column - this.bounds.contentColumns() + 1,
    );
    this.extraRows = Math.max(
      this.extraRows,
      row - this.bounds.contentRows + 1,
    );
    this.layout();
  }

  /// Where columns @p columns and rows @p rows, each `[first, last]`, show
  /// on screen, cut at what the page can show; null where a row of them is
  /// not laid out.
  rectOf(columns: [number, number], rows: [number, number]): ScreenRect | null {
    // a sheet drawn without the grid knows no extent but what it renders
    const reached = this.reach();
    const lastColumnShown = Math.max(reached.column, this.markup.lastColumn());
    const lastRowShown = Math.max(reached.row, this.cells.lastRow());
    const top = this.geometry.rowEdges(Math.min(rows[0], lastRowShown));
    const bottom = this.geometry.rowEdges(Math.min(rows[1], lastRowShown));
    if (top === null || bottom === null) {
      return null;
    }
    const row = Math.min(rows[0], lastRowShown);
    const left = this.geometry.columnEdges(
      Math.min(columns[0], lastColumnShown),
      row,
    );
    const right = this.geometry.columnEdges(
      Math.min(columns[1], lastColumnShown),
      row,
    );
    // a sort may show the later row first
    const start = Math.min(top.start, bottom.start);
    return {
      left: left.start,
      top: start,
      width: right.end - left.start,
      height: Math.max(top.end, bottom.end) - start,
    };
  }

  /// Marks @p position as the empty cell pinned, null for none.
  mark(position: CellPosition | null) {
    this.emptyPin = position;
    if (this.layers !== null) {
      this.layers.placeMark(position);
    }
  }

  layout() {
    if (this.layers === null) {
      return;
    }
    if (this.layers.layout(this.extraColumns, this.extraRows)) {
      this.refresh();
    }
    this.layers.placeMark(this.emptyPin);
  }

  // Keeps two screens of grid past what the reader sees, up to the format's
  // last row and column: a fling stops at the edge only until the next look.
  private grow() {
    const at = this.geometry.view();
    const screenWidth = window.innerWidth / at.factor;
    const screenHeight = window.innerHeight / at.factor;
    if (this.bounds.growsRight) {
      const wanted = Math.ceil(
        (at.right + 2 * screenWidth - this.geometry.contentWidth()) /
          this.bounds.cellWidth(),
      );
      this.extraColumns = Math.max(
        0,
        Math.min(
          this.bounds.maximum![0] - this.bounds.contentColumns(),
          Math.max(this.extraColumns, wanted),
        ),
      );
    }
    if (this.bounds.growsDown) {
      const needed = Math.ceil(
        (at.bottom + 2 * screenHeight - this.geometry.belowTop()) /
          this.bounds.cellHeight(),
      );
      this.extraRows = Math.max(
        0,
        Math.min(
          this.bounds.maximum![1] - this.bounds.contentRows,
          Math.floor(
            (heightLimit - this.geometry.belowTop()) / this.bounds.cellHeight(),
          ),
          Math.max(this.extraRows, needed),
        ),
      );
    }
  }

  refresh() {
    if (!this.on || this.scheduled) {
      return;
    }
    // a timer, not a frame: a page in the background gets few frames
    this.scheduled = true;
    this.markup.context.timeout(() => {
      this.scheduled = false;
      if (this.on) {
        this.grow();
        this.layout();
      }
    }, 30);
  }

  // The empty cell under a click, or null.
  cellUnder(event: MouseEvent): CellPosition | null {
    const at = this.geometry.view();
    const x = (event.clientX - at.box.left) / at.factor;
    const y = (event.clientY - at.box.top) / at.factor;
    let column: number | null = null;
    if (x >= this.geometry.contentWidth()) {
      column =
        this.bounds.contentColumns() +
        Math.floor(
          (x - this.geometry.contentWidth()) / this.bounds.cellWidth(),
        );
    } else {
      const headers = this.markup.columnHeaders();
      for (let i = 0; i < headers.length; ++i) {
        if (x < headers[i].offsetLeft + headers[i].offsetWidth) {
          column = i;
          break;
        }
      }
    }
    let row: number | null = null;
    if (y >= this.geometry.belowTop()) {
      row =
        this.bounds.contentRows +
        Math.floor((y - this.geometry.belowTop()) / this.bounds.cellHeight());
    } else {
      this.geometry.rowsBetween(y, y, (tr) => {
        row = row === null ? rowOf(tr) : row;
      });
    }
    return column === null || row === null || !this.inGrid(column, row)
      ? null
      : { column, row };
  }

  setGrid(enabled: boolean) {
    const next =
      Boolean(enabled) &&
      this.bounds.extent !== null &&
      this.bounds.maximum !== null &&
      this.bounds.defaultSize !== null;
    if (next === this.on) {
      return this.on;
    }
    this.on = next;
    if (this.on) {
      if (this.layers === null) {
        this.layers = new GridLayers(this.markup, this.bounds, this.geometry);
      }
      this.markup.table.classList.add("odr-sheet-grid");
      this.grow();
      this.layout();
    } else {
      this.markup.table.classList.remove("odr-sheet-grid");
      this.mark(null);
    }
    return this.on;
  }

  reveal(column: number, row: number) {
    const target = this.cells.cellAt(column, row) || this.layers!.mark;
    // the headers stick over what scrolls under them
    target.style.scrollMargin = `${this.markup.headerRow.offsetHeight}px 0 0 ${this.geometry.gutterWidth()}px`;
    target.scrollIntoView({ block: "nearest", inline: "nearest" });
    target.style.scrollMargin = "";
    this.refresh();
  }

  // The last column and row the page can show: the format's, short of the
  // browser's height limit, where the grid is drawn; else the content's.
  reach(): CellPosition {
    let column = this.bounds.contentColumns() - 1;
    let row = this.bounds.contentRowCount() - 1;
    if (this.on && this.bounds.growsRight) {
      column = this.bounds.maximum![0] - 1;
    }
    if (this.on && this.bounds.growsDown) {
      const below = this.layers === null ? 0 : this.geometry.belowTop();
      row = Math.min(
        this.bounds.maximum![1] - 1,
        this.bounds.contentRows -
          1 +
          Math.floor((heightLimit - below) / this.bounds.cellHeight()),
      );
    }
    return { column, row };
  }
}
