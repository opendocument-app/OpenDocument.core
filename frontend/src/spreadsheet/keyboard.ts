// The keys that move the pin and widen the selection.
import type { CellPosition } from "../../page-api";
import { odr } from "../odr.ts";
import type { SheetBounds } from "./bounds.ts";
import type { SheetCells } from "./cells.ts";
import type { SheetGrid } from "./grid.ts";
import { jumpTarget } from "./jump.ts";
import type { Step } from "./jump.ts";
import type { SheetMarkup } from "./markup.ts";
import type { CellSelection } from "./selection.ts";

const arrows: Record<string, Step | undefined> = {
  ArrowUp: [0, -1],
  ArrowDown: [0, 1],
  ArrowLeft: [-1, 0],
  ArrowRight: [1, 0],
};

/// Whether a key at @p target types into a field the page or the host owns.
export function typingIn(target: EventTarget | null) {
  return (
    target !== null &&
    ((target as HTMLElement).isContentEditable ||
      /^(INPUT|TEXTAREA|SELECT)$/.test((target as HTMLElement).tagName))
  );
}

export class SheetKeyboard {
  private readonly markup: SheetMarkup;
  private readonly cells: SheetCells;
  private readonly bounds: SheetBounds;
  private readonly grid: SheetGrid;
  private readonly selection: CellSelection;

  constructor(
    markup: SheetMarkup,
    cells: SheetCells,
    bounds: SheetBounds,
    grid: SheetGrid,
    selection: CellSelection,
  ) {
    this.markup = markup;
    this.cells = cells;
    this.bounds = bounds;
    this.grid = grid;
    this.selection = selection;

    // Navigation, not editing: a read-only sheet has a pin to clear.
    if (odr.takesKeys("navigation")) {
      document.addEventListener("keydown", (event) => {
        if (event.key === "Escape") {
          this.selection.pin(-1, null, null);
        }
      });
      document.addEventListener(
        "keydown",
        (event) => this.navigationKey(event),
        true,
      );
    }
  }

  private isFilled(column: number, row: number) {
    const cell = this.cells.cellAt(column, row);
    return cell !== null && cell.textContent.trim() !== "";
  }

  /// Ctrl or Cmd with an arrow, Home or End jumps the pin; true where the key
  /// was one of them.
  private jumpKey(event: KeyboardEvent, from: CellPosition) {
    let to: CellPosition;
    if (arrows[event.key] !== undefined) {
      to = jumpTarget(
        {
          content: this.bounds.contentExtent(),
          edge: this.grid.reach(),
          isFilled: (column, row) => this.isFilled(column, row),
          placeOf: (row) => this.cells.placeOf(row),
          rowAt: (place) => this.cells.rowAt(place),
        },
        from,
        arrows[event.key]!,
      );
    } else if (event.key === "Home") {
      to = { column: 0, row: this.cells.rowAt(0) };
    } else if (event.key === "End") {
      const content = this.bounds.contentExtent();
      to = {
        column: content.columns - 1,
        row: this.cells.rowAt(content.rows - 1),
      };
    } else {
      return false;
    }
    if (event.shiftKey) {
      this.widenTo(to);
    } else {
      this.selection.goToCell(to.column, to.row);
    }
    return true;
  }

  private widenTo(position: CellPosition) {
    if (!this.selection.select(position)) {
      return false;
    }
    this.grid.reveal(position.column, position.row);
    return true;
  }

  /// The arrows and Tab move the pin, read-only or not; Shift with an arrow
  /// widens the selection. A move the sheet cannot make is raised as
  /// `odr-sheet-move-refused` for the editor, which knows the cut.
  private navigationKey(event: KeyboardEvent) {
    if (event.altKey || typingIn(event.target)) {
      return;
    }
    const at = this.selection.pinnedPosition();
    if (at === null || at.column === null || at.row === null) {
      return;
    }
    const from =
      event.shiftKey && this.selection.focus !== null
        ? this.selection.focus
        : (at as CellPosition);
    if (event.ctrlKey || event.metaKey) {
      if (!this.jumpKey(event, from)) {
        return;
      }
    } else {
      const step: Step | null =
        arrows[event.key] ||
        (event.key === "Tab" ? [event.shiftKey ? -1 : 1, 0] : null);
      if (step === null) {
        return;
      }
      const widens = event.shiftKey && event.key !== "Tab";
      const base = widens ? from : (at as CellPosition);
      const to = {
        column: base.column + step[0],
        row: step[1] === 0 ? base.row : this.cells.rowBeside(base.row, step[1]),
      };
      if (
        !(widens
          ? this.widenTo(to)
          : this.selection.goToCell(to.column, to.row))
      ) {
        this.markup.table.dispatchEvent(
          new CustomEvent("odr-sheet-move-refused", { detail: to }),
        );
      }
    }
    event.stopPropagation();
    event.preventDefault();
  }
}
