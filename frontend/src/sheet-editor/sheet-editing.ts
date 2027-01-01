// The sheet's editor, attached to `odr.editing`: the cell overlay, the locks,
// the `setCell` and `setCellStyle` ops. The mode itself is `editing`'s.
// Every sheet of the page gets an editor of `sheet.ts` to itself. One
// history holds the steps of all of them in the order taken, because an op on
// one sheet can move what a formula on another names
// (`spreadsheet-editing.md`).

import type { CellSelection } from "../../page-api";
import type { Op } from "../odr.ts";
import { coalesced } from "./ops.ts";
import { Installed } from "../lifecycle.ts";
import { Editors } from "./editors.ts";
import { History } from "./history.ts";
import { Sheets } from "./sheets.ts";
import { Remote } from "./remote.ts";
import { SheetStrokes } from "./strokes.ts";
import { Values } from "./values.ts";

export class SheetEditing extends Installed {
  readonly editors = new Editors(this);
  readonly history = new History(this);
  readonly sheets = new Sheets(this);
  readonly remote = new Remote(this);
  readonly strokes = new SheetStrokes(this);
  readonly values = new Values(this);

  start() {
    this.context.own(() => {
      // a cell taken here can mark others, on any sheet
      this.editors.finish();
      this.editors.all.forEach((editor) => {
        editor.clearMarks();
      });
    });
    // under a single-page layout the editor would stay over the sheet turned to
    this.context.listen(this.context.root, "odr-page-change", () => {
      const shown = this.context.find<HTMLElement>(
        ".odr-sheet.odr-page-current",
      );
      const left = this.editors.all.find(
        (editor) => editor.overlay.isOpen() && editor.sheet.table !== shown,
      );
      if (shown !== null && left !== undefined) {
        left.overlay.finish();
        // the commit selects its cell, and with it the sheet left
        this.parts.sheets!.activate(shown);
      }
    });
    const tables = this.context.findAll<HTMLElement>(".odr-sheet");
    this.sheets.bindSheets(tables);

    /// Loads the evaluator the page carries, which an edit or `enable` does
    /// too. Resolves to whether the page computes its formula cells.
    this.api.editing.loadFormulas = () =>
      Promise.all(
        this.editors.all.map((editor) => editor.formulas.load()),
      ).then((loaded) => loaded.includes(true));
    /// Merged into what is set, on every sheet; an unknown key throws.
    this.api.editing.setSheetOptions = this.sheets.setSheetOptions;
    this.api.editing.getSheetOptions = () =>
      this.editors.active().gestures.getOptions();
    /// The lock on the cell at (@p column, @p row), or null where it has none.
    this.parts.editing.lockAt = (column, row) =>
      this.editors.active().cells.lockAt(column, row);
    /// Whether the cell at (@p column, @p row) refuses a write, which is also
    /// what tells the host.
    this.parts.editing.refuseAt = (column, row) =>
      this.editors.active().cells.refuseAt(column, row);
    /// Opens the editor over a cell, as a double click does.
    this.parts.editing.editAt = (column, row) =>
      this.editors.active().overlay.edit(column, row, null);

    this.parts.editing.attach({
      finish: this.editors.finish,
      /// What an open editor holds, which the log takes once it closes.
      pending: () =>
        ([] as Op[]).concat(
          ...this.editors.all.map((editor) => editor.overlay.pending()),
        ),
      // A cell nothing can commit must keep no overlay open over it.
      disable: this.editors.close,
      operations: () => coalesced(this.history.entries, null, new WeakMap()),
      canUndo: () => this.history.canUndo(),
      canRedo: () => this.history.canRedo(),
      undo: () => this.history.undo(),
      redo: () => this.history.redo(),
      strokes: this.strokes.calls,
      connect: (client) => {
        this.history.connect(client);
      },
      disconnect: () => {
        this.history.disconnect();
      },
      acknowledged: this.history.sent.acknowledged,
      applyRemote: this.remote.applyRemote,
      presence: () => this.editors.active().selection.presence(),
      resolveSelection: (selection: CellSelection) =>
        selection.sheet === undefined
          ? null
          : (this.editors
              .editorOf(selection.sheet)
              ?.selection.resolveSelection(selection) ?? null),
      rebase: this.history.sent.rebase,
      rollback: this.remote.rollback,
      insertSheet: this.sheets.sheetGesture("insertSheet"),
      removeSheet: this.sheets.sheetGesture("removeSheet"),
      moveSheet: this.sheets.sheetGesture("moveSheet"),
      formats: () =>
        this.values.styles
          ? [
              "bold",
              "italic",
              "underline",
              "strikethrough",
              "color",
              "fill",
              "size",
              "align",
            ]
          : [],
      supports: (gesture) => {
        if (gesture.endsWith("Sheet")) {
          return this.sheets.takesSheetOps();
        }
        return (
          (gesture !== "format" && gesture !== "toggle") || this.values.styles
        );
      },
      format: (style) => this.editors.active().formatting.format(style),
      toggle: (property) => this.editors.active().formatting.toggle(property),
      insertRows: (where) => this.editors.active().structure.insertRows(where),
      deleteRows: () =>
        this.editors.active().structure.edit("row", false, false),
      insertColumns: (where) =>
        this.editors.active().structure.insertColumns(where),
      deleteColumns: () =>
        this.editors.active().structure.edit("column", false, false),
      enable: () => {
        this.editors.all.forEach((editor) => {
          editor.enable();
        });
      },
      committed: () => {
        this.editors.all.forEach((editor) => {
          editor.overlay.takeGiven();
        });
        // every sheet reads the log it saved, then it goes, then the marks
        this.editors.all.forEach((editor) => {
          editor.formulas.committed();
        });
        this.history.clear();
        this.editors.repaintAll();
      },
    });
  }
}
