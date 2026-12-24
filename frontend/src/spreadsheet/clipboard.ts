// Copying the cells selected.
import type { Context } from "../lifecycle.ts";
import type { SheetCells } from "./cells.ts";
import { typingIn } from "./keyboard.ts";
import { clipboardText } from "./notation.ts";
import type { CellSelection } from "./selection.ts";
import { textOf } from "./values.ts";

export class SheetClipboard {
  private readonly cells: SheetCells;
  private readonly selection: CellSelection;

  constructor(context: Context, cells: SheetCells, selection: CellSelection) {
    this.cells = cells;
    this.selection = selection;

    context.listen(document, "copy", (event) => {
      if (context.hasKeys(event)) {
        this.copy(event);
      }
    });
  }

  // Copying with nothing selected but cells copies them, tab-separated; text
  // the reader selected is the browser's to copy.
  private copy(event: ClipboardEvent) {
    const range = this.selection.selectionOf();
    const selection = window.getSelection();
    if (
      range === null ||
      (selection !== null && !selection.isCollapsed) ||
      typingIn(event.target)
    ) {
      return;
    }
    const lines = this.selection.selectedRows().map((row) => {
      const fields: string[] = [];
      for (
        let column = range.columns[0];
        column <= range.columns[1];
        ++column
      ) {
        const cell = this.cells.cellAt(column, row);
        const position = cell === null ? null : this.cells.positionOf(cell);
        // a merge is copied once, at its anchor
        fields.push(
          position !== null &&
            position.column === column &&
            position.row === row
            ? clipboardText(textOf(cell!))
            : "",
        );
      }
      return fields.join("\t");
    });
    event.clipboardData!.setData("text/plain", lines.join("\n"));
    event.preventDefault();
  }
}
