// Sorting the rows of a sheet by a column, off a control in its header.
import type { Context } from "../lifecycle.ts";
import { rowOf } from "./cells.ts";
import type { SheetCells } from "./cells.ts";
import type { SheetMarkup } from "./markup.ts";
import { toNumber } from "./notation.ts";
import type { CellSelection } from "./selection.ts";
import { BLANK, compareKeys, NUMBER, TEXT } from "./sort-order.ts";
import type { SortKey } from "./sort-order.ts";

export function addSortControl(context: Context, header: HTMLElement) {
  const control = document.createElement("span");
  control.className = "odr-sheet-sort";
  header.appendChild(control);
  context.own(() => control.remove());
}

function keyOf(row: HTMLTableRowElement, index: number): SortKey {
  const cell = row.children[index];
  const text = cell === undefined ? "" : cell.textContent.trim();
  if (cell === undefined) {
    return { rank: BLANK, value: 0 };
  }
  // a date, a time and a formatted number state their value
  const stated = cell.getAttribute("data-odr-value");
  const value =
    stated !== null
      ? Number(stated)
      : cell.classList.contains("odr-value-type-float")
        ? toNumber(text)
        : NaN;
  return Number.isFinite(value)
    ? { rank: NUMBER, value }
    : { rank: text === "" ? BLANK : TEXT, value: text };
}

export class SheetSorting {
  private readonly markup: SheetMarkup;
  private readonly cells: SheetCells;
  private readonly selection: CellSelection;
  // The control of the column sorted by. It stays so while an edit has the
  // column out of the page.
  private sorted: Element | null = null;
  private direction = 0;

  constructor(
    markup: SheetMarkup,
    cells: SheetCells,
    selection: CellSelection,
  ) {
    this.markup = markup;
    this.cells = cells;
    this.selection = selection;
  }

  // A `rowspan` would reach into a row no longer beneath it and a `colspan`
  // breaks the column index, so a merged sheet gets no sort control. Nor does
  // one whose rows load as the reader comes near: a sort needs them all.
  offerControls() {
    const element = this.markup.element;
    if (
      this.cells.merged ||
      element.querySelector("[data-odr-chunk-src]") !== null
    ) {
      return;
    }
    this.markup.columnHeaders().forEach((header) => {
      const letters = header.textContent;
      addSortControl(this.markup.context, header);
      (header.lastChild as Element).setAttribute(
        "title",
        `sort by column ${letters}`,
      );
    });

    this.markup.context.listen(
      element,
      "click",
      (event) => this.clicked(event),
      true,
    );
  }

  private clicked(event: MouseEvent) {
    const control = (event.target as Element).closest(".odr-sheet-sort");
    if (control === null) {
      return;
    }
    // The header itself pins the column; only this control sorts it.
    event.stopPropagation();

    const index = (control.parentElement as HTMLTableCellElement).cellIndex;
    const direction =
      control !== this.sorted ? 1 : this.direction === 1 ? -1 : 0;

    this.sortBy(index, direction);

    this.sorted?.classList.remove("odr-sheet-sort-asc", "odr-sheet-sort-desc");
    if (direction !== 0) {
      control.classList.add(
        direction === 1 ? "odr-sheet-sort-asc" : "odr-sheet-sort-desc",
      );
    }
    this.sorted = direction === 0 ? null : control;
    this.direction = direction;
  }

  // Puts @p rows back into the chunks in their order, each chunk holding as
  // many as it did. A merged sheet has no sort, so no `rowspan` moves.
  private reorder(rows: HTMLTableRowElement[]) {
    const counts = Array.from(
      this.markup.chunks,
      (chunk) => chunk.tBodies[0].rows.length,
    );
    let at = 0;
    for (let c = 0; c < this.markup.chunks.length; ++c) {
      const fragment = document.createDocumentFragment();
      for (let i = 0; i < counts[c]; ++i) {
        fragment.appendChild(rows[at++]);
      }
      this.markup.chunks[c].tBodies[0].appendChild(fragment);
    }
    this.cells.invalidate();
    this.selection.paintSelection();
  }

  private sortBy(index: number, direction: number) {
    const rows = Array.from(this.markup.bodyRows());
    // the labels state the file's order, whatever an edit added or took
    if (direction === 0) {
      this.reorder(rows.sort((a, b) => rowOf(a) - rowOf(b)));
      return;
    }

    const keys = new Map<HTMLTableRowElement, SortKey>();
    for (const row of rows) {
      keys.set(row, keyOf(row, index));
    }

    // The stable sort keeps the document's order for ties.
    rows.sort((a, b) => compareKeys(keys.get(a)!, keys.get(b)!, direction));
    this.reorder(rows);
  }
}
