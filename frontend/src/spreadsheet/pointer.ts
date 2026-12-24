// The mouse and touch on a sheet: hovering, clicking, and dragging a selection.
import type { Odr } from "../../page-api";
import type { SheetCells } from "./cells.ts";
import type { SheetGrid } from "./grid.ts";
import type { SheetMarkup } from "./markup.ts";
import type { RaisedCell } from "./raised.ts";
import type { CellSelection } from "./selection.ts";
import type { ColumnWash } from "./wash.ts";

/// Whether the sheet is in the mode that writes cells. The editor is a
/// script of its own, and a read-only view carries none of it.
function editingEnabled(odr: Odr) {
  return (
    odr.editing !== undefined &&
    typeof odr.editing.isEnabled === "function" &&
    odr.editing.isEnabled()
  );
}

export class SheetPointer {
  private readonly markup: SheetMarkup;
  private readonly cells: SheetCells;
  private readonly raised: RaisedCell;
  private readonly wash: ColumnWash;
  private readonly grid: SheetGrid;
  private readonly selection: CellSelection;
  private dragFrom: HTMLTableCellElement | null = null;
  private dragged = false;

  constructor(
    markup: SheetMarkup,
    cells: SheetCells,
    raised: RaisedCell,
    wash: ColumnWash,
    grid: SheetGrid,
    selection: CellSelection,
  ) {
    this.markup = markup;
    this.cells = cells;
    this.raised = raised;
    this.wash = wash;
    this.grid = grid;
    this.selection = selection;

    const context = markup.context;
    context.own(() => this.endDrag());
    if (grid.layers !== null) {
      const clicked = (event: MouseEvent) => this.gridClicked(event);
      context.listen(grid.layers.below, "click", clicked);
      context.listen(grid.layers.right, "click", clicked);
    }

    const table = markup.table;
    context.listen(table, "mouseover", (event) => {
      this.hover(
        this.wash.rulerColumn(
          (event.target as Element).closest<HTMLTableCellElement>("td,th"),
        ),
      );
    });
    context.listen(table, "mouseleave", () => {
      this.wash.hovered = -1;
      this.wash.paint();
    });
    context.listen(table, "click", (event) => this.clicked(event));
    context.listen(table, "pointerdown", (event) => this.pressed(event));
    context.listen(table, "pointermove", (event) => this.moved(event));
    const endDrag = () => this.endDrag();
    context.listen(document, "pointerup", endDrag);
    context.listen(document, "pointercancel", endDrag);

    // The canvas around the sheet included, the editor over a cell not.
    context.listen(document, "click", (event) => {
      if (
        context.reaches(event.target) &&
        (event.target as Element).closest(".odr-sheet") !== table &&
        (event.target as Element).closest(".odr-sheet-editor") === null
      ) {
        this.selection.pin(-1, null, null);
      }
    });
  }

  private hover(column: number) {
    if (column !== this.wash.hovered) {
      this.wash.hovered = column;
      this.wash.paint();
    }
  }

  private gridClicked(event: MouseEvent) {
    const position = this.grid.cellUnder(event);
    if (position !== null) {
      this.selection.pinAt(position);
    }
  }

  private clicked(event: MouseEvent) {
    // Selecting inside what is raised must not put the cell back.
    if (this.raised.holds(event.target as Node)) {
      return;
    }

    const cell = (event.target as Element).closest<HTMLTableCellElement>(
      "td,th",
    );
    if (cell === null) {
      return;
    }

    if (
      event.shiftKey &&
      cell.tagName === "TD" &&
      this.selection.select(this.cells.positionOf(cell)!)
    ) {
      return;
    }

    // the click that ends a drag lands on a cell the drag already selected
    if (this.dragged) {
      this.dragged = false;
      return;
    }

    if (cell === this.selection.pinnedCell && this.selection.focus !== null) {
      this.selection.focus = null;
      this.selection.paintSelection();
      return;
    }

    // Clicking what is pinned clears it - but `detail` counts the clicks, and
    // the second of a double click is the reader selecting a word. Clearing
    // the pin under that flickers the border off again. A cell in an edited
    // sheet holds its pin too, because the editor opens over that cell and
    // reads it. A header opens none, so it still clears.
    if (cell === this.selection.pinnedCell) {
      const takenByEditor =
        editingEnabled(this.markup.context.inner) && cell.tagName === "TD";
      if (event.detail <= 1 && !takenByEditor) {
        this.selection.pin(-1, null, null);
      }
      return;
    }

    if (cell.classList.contains("odr-sheet-column-header")) {
      this.selection.pin(this.wash.rulerColumn(cell), null, cell);
    } else if (cell.classList.contains("odr-sheet-row-header")) {
      this.selection.pin(-1, cell.parentElement as HTMLTableRowElement, cell);
    } else if (cell.classList.contains("odr-sheet-corner")) {
      this.selection.pin(-1, null, null);
    } else {
      this.selection.pin(
        this.wash.rulerColumn(cell),
        cell.parentElement as HTMLTableRowElement,
        cell,
      );
    }
  }

  // A mouse drawn across cells spans a selection, and within one cell selects
  // its text; a touch scrolls.
  private pressed(event: PointerEvent) {
    const cell = (event.target as Element).closest("td");
    this.dragged = false;
    this.dragFrom =
      event.pointerType === "mouse" &&
      event.button === 0 &&
      !event.shiftKey &&
      cell !== null
        ? cell
        : null;
  }

  private moved(event: PointerEvent) {
    if (this.dragFrom === null || (event.buttons & 1) === 0) {
      this.dragFrom = null;
      return;
    }
    const cell = (event.target as Element).closest("td");
    if (
      cell === null ||
      (cell === this.dragFrom && this.selection.focus === null)
    ) {
      return;
    }
    if (this.selection.pinnedCell !== this.dragFrom) {
      this.selection.pin(
        this.wash.rulerColumn(this.dragFrom),
        this.dragFrom.parentElement as HTMLTableRowElement,
        this.dragFrom,
      );
    }
    event.preventDefault();
    window.getSelection()!.removeAllRanges();
    this.markup.table.classList.add("odr-sheet-dragging");
    this.dragged = true;
    this.selection.select(this.cells.positionOf(cell)!);
  }

  private endDrag() {
    this.dragFrom = null;
    this.markup.table.classList.remove("odr-sheet-dragging");
  }
}
