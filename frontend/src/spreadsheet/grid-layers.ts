// The layers the grid draws past the content: gridlines are backgrounds, and
// only the labels in view are elements.
import type { CellPosition } from "../../page-api";
import type { SheetBounds } from "./bounds.ts";
import type { SheetGeometry } from "./geometry.ts";
import type { SheetMarkup } from "./markup.ts";
import { columnName } from "./notation.ts";

interface ViewBox {
  left: number;
  top: number;
  right: number;
  bottom: number;
}

function element(name: string, className: string) {
  const created = document.createElement(name);
  created.className = className;
  return created;
}

export class GridLayers {
  private readonly markup: SheetMarkup;
  private readonly bounds: SheetBounds;
  private readonly geometry: SheetGeometry;
  readonly below: HTMLElement;
  readonly right: HTMLElement;
  /// The outline of the empty cell pinned.
  readonly mark: HTMLElement;
  private readonly belowColumns: HTMLElement;
  private readonly belowContent: HTMLElement;
  private readonly gutter: HTMLElement;
  private readonly ruler: HTMLElement;
  private readonly measure: HTMLElement;
  /// By how much the gutter made the sheet wider.
  private widened = 0;
  private readonly rowLabels: HTMLElement[] = [];
  private readonly columnLabels: HTMLElement[] = [];
  private readonly rowLines: HTMLElement[] = [];

  constructor(
    markup: SheetMarkup,
    bounds: SheetBounds,
    geometry: SheetGeometry,
  ) {
    this.markup = markup;
    this.bounds = bounds;
    this.geometry = geometry;

    const sheet = markup.element;
    this.below = element("div", "odr-sheet-grid-below");
    const belowLines = element("div", "odr-sheet-grid-lines");
    this.belowColumns = element("div", "odr-sheet-grid-columns");
    this.belowContent = element("div", "odr-sheet-grid-content");
    this.gutter = element("div", "odr-sheet-grid-gutter");
    this.below.appendChild(belowLines);
    this.below.appendChild(this.belowColumns);
    this.below.appendChild(this.belowContent);
    this.below.appendChild(this.gutter);
    this.right = element("div", "odr-sheet-grid-right");
    this.ruler = element("div", "odr-sheet-grid-ruler");
    // labels, not content: search and read-aloud pass over them
    this.gutter.setAttribute("aria-hidden", "true");
    this.ruler.setAttribute("aria-hidden", "true");
    this.mark = element("div", "odr-sheet-grid-pin");
    this.measure = element("span", "odr-sheet-grid-measure");
    this.gutter.appendChild(this.measure);
    sheet.appendChild(this.below);
    sheet.appendChild(this.right);
    sheet.insertBefore(this.ruler, markup.head.nextSibling);
    sheet.appendChild(this.mark);
    markup.below = this.below;
    markup.context.own(() => {
      [this.below, this.right, this.ruler, this.mark].forEach((layer) => {
        layer.remove();
      });
      sheet.classList.remove("odr-sheet-grid");
      markup.widen(-this.widened);
    });
  }

  // The row numbers past the content outgrow the gutter the content needed:
  // it widens to the widest in view, as a desktop application's does, and
  // never narrows back. True where it widened.
  private fitGutter(label: string) {
    this.measure.textContent = label;
    const needed = Math.ceil(this.measure.offsetWidth) + 8;
    const current = this.geometry.gutterWidth();
    if (needed <= current) {
      return false;
    }
    this.markup.context.setStyle(
      this.markup.element,
      "--odr-sheet-gutter",
      `${needed}px`,
    );
    this.markup.widen(needed - current);
    this.widened += needed - current;
    return true;
  }

  // Reuses the first @p count children of @p list, making more as needed.
  private reuse(
    list: HTMLElement[],
    parent: HTMLElement,
    count: number,
    className: string,
  ) {
    while (list.length < count) {
      list.push(parent.appendChild(element("div", className)));
    }
    for (let i = 0; i < list.length; ++i) {
      list[i].style.display = i < count ? "" : "none";
    }
  }

  /// Marks the empty cell at @p position, none where it is null.
  placeMark(position: CellPosition | null) {
    const mark = this.mark;
    const row = position === null ? null : this.geometry.rowBox(position.row);
    if (row === null) {
      mark.style.display = "none";
      return;
    }
    const column = this.geometry.columnBox(position!.column);
    mark.style.display = "";
    mark.style.left = `${column.left}px`;
    mark.style.top = `${row.top}px`;
    mark.style.width = `${column.width}px`;
    mark.style.height = `${row.height}px`;
  }

  // Lays the layers out for the extent the grid has grown to, and writes the
  // labels and lines in view. True where the gutter widened.
  layout(extraColumns: number, extraRows: number) {
    const width = this.bounds.cellWidth();
    const height = this.bounds.cellHeight();
    const content = this.geometry.contentWidth();
    const extraWidth = extraColumns * width;
    const gutter = this.geometry.gutterWidth();
    const below = this.below;

    below.style.display = extraRows > 0 ? "" : "none";
    below.style.width = `${content + extraWidth}px`;
    below.style.height = `${extraRows * height}px`;
    this.markup.context.setStyle(
      this.markup.element,
      "--odr-grid-width",
      `${width}px`,
    );
    this.markup.context.setStyle(
      this.markup.element,
      "--odr-grid-height",
      `${height}px`,
    );
    this.belowColumns.style.left = `${content}px`;
    this.belowColumns.style.width = `${extraWidth}px`;
    this.belowContent.style.left = `${gutter}px`;
    this.belowContent.style.width = `${content - gutter}px`;
    // a line on the left of each column of the content, as its cells draw one
    const stops: string[] = [];
    this.markup.columnHeaders().forEach((header) => {
      const x = header.offsetLeft - gutter;
      stops.push(
        `linear-gradient(var(--odr-sheet-line),var(--odr-sheet-line)) ${
          x
        }px 0/1px 100% no-repeat`,
      );
    });
    this.belowContent.style.background = stops.join(",");
    this.gutter.style.width = `${gutter}px`;

    const rowsTop = this.markup.head.offsetTop + this.markup.head.offsetHeight;
    const right = this.right;
    right.style.display = extraColumns > 0 ? "" : "none";
    right.style.left = `${content}px`;
    right.style.top = `${rowsTop}px`;
    right.style.width = `${extraWidth}px`;
    right.style.height = `${Math.max(0, this.geometry.belowTop() - rowsTop)}px`;

    const ruler = this.ruler;
    ruler.style.display = extraColumns > 0 ? "" : "none";
    ruler.style.marginLeft = `${content}px`;
    ruler.style.width = `${extraWidth}px`;
    ruler.style.height = `${this.markup.head.offsetHeight}px`;
    ruler.style.marginTop = `${-this.markup.head.offsetHeight}px`;

    return this.labels(extraColumns, extraRows);
  }

  // The row numbers and column letters in view, and the lines beside the
  // content's rows in view. True where the gutter widened.
  private labels(extraColumns: number, extraRows: number) {
    let at: ViewBox = this.geometry.view();
    // half a screen past the view on every side, so a quick scroll shows none
    // missing before the next layout
    const marginX = (at.right - at.left) / 2;
    const marginY = (at.bottom - at.top) / 2;
    at = {
      left: at.left - marginX,
      right: at.right + marginX,
      top: at.top - marginY,
      bottom: at.bottom + marginY,
    };
    const width = this.bounds.cellWidth();
    const height = this.bounds.cellHeight();
    const top = this.geometry.belowTop();

    const firstRow = Math.max(0, Math.floor((at.top - top) / height));
    const endRow = Math.min(extraRows, Math.ceil((at.bottom - top) / height));
    const rowCount = Math.max(0, endRow - firstRow);
    this.reuse(this.rowLabels, this.gutter, rowCount, "odr-sheet-grid-label");
    for (let i = 0; i < rowCount; ++i) {
      const label = this.rowLabels[i];
      label.style.top = `${(firstRow + i) * height}px`;
      label.style.height = `${height}px`;
      label.textContent = String(this.bounds.contentRows + firstRow + i + 1);
    }
    const widest = String(this.bounds.contentRows + firstRow + rowCount);
    const widened = rowCount > 0 && this.fitGutter(widest);

    const content = this.geometry.contentWidth();
    const columns = this.bounds.contentColumns();
    const firstColumn = Math.max(0, Math.floor((at.left - content) / width));
    const endColumn = Math.min(
      extraColumns,
      Math.ceil((at.right - content) / width),
    );
    const columnCount = Math.max(0, endColumn - firstColumn);
    this.reuse(
      this.columnLabels,
      this.ruler,
      columnCount,
      "odr-sheet-grid-label",
    );
    for (let j = 0; j < columnCount; ++j) {
      const letters = this.columnLabels[j];
      letters.style.left = `${(firstColumn + j) * width}px`;
      letters.style.width = `${width}px`;
      letters.textContent = columnName(columns + firstColumn + j);
    }

    // beside the content, a line on top of each row in view
    const lines: number[] = [];
    const rowsTop = this.right.offsetTop;
    if (extraColumns > 0) {
      this.geometry.rowsBetween(at.top, at.bottom, (_, y) => {
        lines.push(y - rowsTop);
      });
    }
    this.reuse(
      this.rowLines,
      this.right,
      lines.length,
      "odr-sheet-grid-row-line",
    );
    for (let m = 0; m < lines.length; ++m) {
      this.rowLines[m].style.top = `${lines[m]}px`;
    }
    return widened;
  }
}
