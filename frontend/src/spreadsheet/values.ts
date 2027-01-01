// What the cells of a sheet show, read and written as an op states it.
import type { CellValue } from "../odr.ts";
import type { SheetCells } from "./cells.ts";
import { toNumber } from "./notation.ts";
import { boxOf } from "./raised.ts";
import type { RaisedCell } from "./raised.ts";
import type { SheetReflow } from "./reflow.ts";

// The run a write goes through, so its style survives; the cell itself
// where it writes its string without one.
function runOf(cell: HTMLElement) {
  let box = boxOf(cell);
  while (
    box?.childElementCount === 1 &&
    box.firstElementChild!.tagName === "X-S"
  ) {
    box = box.firstElementChild as HTMLElement;
  }
  return box;
}

// The text of a cell as an op states it: a line per block and per break.
export function textOf(node: Node): string {
  let text = "";
  let blocks = 0;
  for (let child = node.firstChild; child !== null; child = child.nextSibling) {
    if (child.nodeType === Node.TEXT_NODE) {
      text += child.nodeValue;
    } else if ((child as Element).tagName === "BR") {
      text += "\n";
    } else if (child.nodeType === Node.ELEMENT_NODE) {
      if ((child as Element).tagName === "X-P" && blocks++ > 0) {
        text += "\n";
      }
      text += textOf(child);
    }
  }
  return text;
}

export class CellValues {
  private readonly cells: SheetCells;
  private readonly raised: RaisedCell;
  private readonly reflow: SheetReflow;

  constructor(cells: SheetCells, raised: RaisedCell, reflow: SheetReflow) {
    this.cells = cells;
    this.raised = raised;
    this.reflow = reflow;
  }

  // What the page shows at a position, shaped the way an op states a value.
  valueAt(column: number, row: number): CellValue | null {
    const cell = this.cells.cellAt(column, row);
    if (cell === null) {
      return null;
    }
    const text = textOf(cell);
    const kind = cell.classList.contains("odr-value-type-float")
      ? "number"
      : cell.classList.contains("odr-value-type-date")
        ? "date"
        : cell.classList.contains("odr-value-type-time")
          ? "time"
          : null;
    if (kind !== null) {
      // a formatted number, a date and a time state their value, a plain
      // number is its text
      const stated = cell.getAttribute("data-odr-value");
      const number =
        stated !== null
          ? Number(stated)
          : kind === "number"
            ? toNumber(text)
            : NaN;
      if (Number.isFinite(number)) {
        return { type: kind, number, text };
      }
    }
    return text === "" ? { type: "empty" } : { type: "string", text };
  }

  /// As `valueAt`, with a boolean and an error as what they are, which a formula
  /// reads and `setCell` does not state.
  shownAt(column: number, row: number): CellValue | null {
    const value = this.valueAt(column, row);
    if (value === null) {
      return null;
    }
    const cell = this.cells.cellAt(column, row)!;
    const type = cell.getAttribute("data-odr-type");
    if (type === "boolean") {
      return {
        type: "boolean",
        number: cell.getAttribute("data-odr-value") === "1" ? 1 : 0,
        text: value.text!,
      };
    }
    // without a text it is empty, and its formula computes as one without a
    // result
    return type === "error" && value.type !== "empty"
      ? { type: "error", text: value.text }
      : value;
  }

  // The expression a formula cell computes, as the file spells it. Null for a
  // cell holding none, and for a read-only render, which writes no scaffolding.
  formulaAt(column: number, row: number) {
    const cell = this.cells.cellAt(column, row);
    return cell === null ? null : cell.getAttribute("data-odr-formula");
  }

  // Shows @p value at a position, as a write leaves the cell, and reflows
  // the row around it.
  showValue(column: number, row: number, value: CellValue) {
    const cell = this.cells.cellAt(column, row);
    if (cell === null) {
      return false;
    }
    this.raised.lower();
    let run = runOf(cell);
    const blocks = cell.querySelectorAll(":scope > x-p");
    if (run === null && blocks.length === cell.childElementCount) {
      // the lines go into the first block, as the file writes them
      for (let i = 1; i < blocks.length; ++i) {
        blocks[i].remove();
      }
      run = runOf(cell);
    }
    if (run === null) {
      return false;
    }
    run.textContent = value.type === "empty" ? "" : value.text;
    cell.classList.toggle("odr-value-type-float", value.type === "number");
    cell.classList.toggle("odr-value-type-date", value.type === "date");
    cell.classList.toggle("odr-value-type-time", value.type === "time");
    if (value.number !== undefined) {
      cell.setAttribute("data-odr-value", String(value.number));
    } else {
      cell.removeAttribute("data-odr-value");
    }
    // a boolean and an error, which a formula reads as what they are
    if (value.type === "boolean" || value.type === "error") {
      cell.setAttribute("data-odr-type", value.type);
    } else {
      cell.removeAttribute("data-odr-type");
    }
    this.reflow.reflow(row);
    return true;
  }
}
