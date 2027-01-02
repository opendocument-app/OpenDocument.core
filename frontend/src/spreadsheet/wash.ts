// The washes over the column hovered and the column pinned.
import type { SheetCells } from "./cells.ts";
import type { SheetMarkup } from "./markup.ts";

export class ColumnWash {
  private readonly cells: SheetCells;
  hovered = -1;
  pinnedColumn = -1;
  private readonly style: HTMLStyleElement;
  // this sheet's own, where a page holds several
  private readonly scoped: string;

  constructor(markup: SheetMarkup, cells: SheetCells) {
    this.cells = cells;
    this.style = document.createElement("style");
    document.head.appendChild(this.style);
    markup.context.own(() => this.style.remove());

    const element = markup.element;
    this.scoped = markup.context.scope();
    this.scoped += element.hasAttribute("data-odr-sheet")
      ? `.odr-sheet[data-odr-sheet="${element.getAttribute("data-odr-sheet")}"]`
      : ".odr-sheet";
  }

  // Column 0 is the gutter, which labels no column.
  private columnRule(index: number, wash: string, scope: string) {
    if (index < 1) {
      return "";
    }
    return `${this.scoped} ${scope}tr>:nth-child(${
      index + 1
    }){background-image:linear-gradient(${wash},${wash})}`;
  }

  // The ruler reacts harder than the cells: it is the label being followed.
  paint() {
    const rules =
      this.columnRule(this.hovered, "var(--odr-sheet-wash)", "") +
      this.columnRule(this.pinnedColumn, "var(--odr-sheet-wash-pinned)", "") +
      this.columnRule(this.hovered, "var(--odr-sheet-wash-ruler)", "thead ") +
      this.columnRule(
        this.pinnedColumn,
        "var(--odr-sheet-wash-ruler)",
        "thead ",
      );
    // the same rules written again restyle every cell in WebKit
    if (rules !== this.style.textContent) {
      this.style.textContent = rules;
    }
  }

  // What the wash paints: the cell's place among the ones written beside it,
  // gutter included, which is what `nth-child` counts. Not a position - a
  // merge writes nothing for a covered one, and gets no wash either.
  rulerColumn(cell: HTMLTableCellElement | null) {
    return cell !== null && !this.cells.merged ? cell.cellIndex : -1;
  }
}
