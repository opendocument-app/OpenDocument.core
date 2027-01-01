// The tables of a sheet: the ruler, and one for each chunk of rows
// (`lazy-loading.md` decision 3).
import type { Context } from "../lifecycle.ts";

export class SheetMarkup {
  readonly context: Context;
  readonly element: HTMLElement;
  readonly head: HTMLTableElement;
  readonly headerRow: HTMLTableRowElement;
  readonly chunks: HTMLCollectionOf<HTMLTableElement>;
  /// The layer the grid draws below the rows, null where it draws none.
  below: HTMLElement | null = null;

  constructor(context: Context, element: HTMLElement) {
    this.context = context;
    this.element = element;
    this.head = element.querySelector<HTMLTableElement>(".odr-sheet-head")!;
    this.headerRow = this.head.tHead!.rows[0];
    this.chunks = element.getElementsByClassName(
      "odr-sheet-rows",
    ) as HTMLCollectionOf<HTMLTableElement>;
  }

  // Every row of every chunk, in the order the page shows them.
  bodyRows() {
    return this.element.querySelectorAll<HTMLTableRowElement>(
      ".odr-sheet-rows>tbody>tr",
    );
  }

  // The `tbody` a row goes into past the last one, a new chunk where every
  // chunk went with the rows it held.
  lastBody() {
    if (this.chunks.length > 0) {
      return this.chunks[this.chunks.length - 1].tBodies[0];
    }
    const chunk = document.createElement("table");
    chunk.className = "odr-sheet-rows odr-chunk odr-chunk-near";
    chunk.appendChild(this.cloneColumns());
    chunk.appendChild(document.createElement("tbody"));
    this.element.insertBefore(chunk, this.below);
    const chunks = this.context.parts.chunks;
    if (chunks !== undefined) {
      chunks.observe(chunk);
    }
    return chunk.tBodies[0];
  }

  // The `col`s of the ruler, for a table that has none.
  private cloneColumns() {
    const fragment = document.createDocumentFragment();
    this.head.querySelectorAll("col").forEach((col) => {
      fragment.appendChild(col.cloneNode(false));
    });
    return fragment;
  }

  // Every table states the sheet's width, so a column that goes in or out
  // changes it by @p pixels.
  widen(pixels: number) {
    const width = parseFloat(
      this.element.style.getPropertyValue("--odr-sheet-width"),
    );
    if (!isNaN(width)) {
      this.element.style.setProperty(
        "--odr-sheet-width",
        `${width + pixels}px`,
      );
    }
  }

  // Takes a chunk with no row left away, because it would keep its height.
  // One that has not loaded its rows yet keeps them to come.
  dropEmptyChunks() {
    for (let i = this.chunks.length - 1; i >= 0; --i) {
      if (
        this.chunks[i].tBodies[0].rows.length === 0 &&
        !this.chunks[i].hasAttribute("data-odr-chunk-src")
      ) {
        this.chunks[i].remove();
      }
    }
  }

  // The headers of the columns, the corner left out.
  columnHeaders() {
    return Array.from(this.headerRow.cells).slice(1);
  }

  lastColumn() {
    return this.headerRow.children.length - 2;
  }
}
