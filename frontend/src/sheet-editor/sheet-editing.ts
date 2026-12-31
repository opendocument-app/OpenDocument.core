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
      this.editors.onEach("finish")();
      this.editors.onEach("clearMarks")();
    });
    // under a single-page layout the editor would stay over the sheet turned to
    this.context.listen(this.context.root, "odr-page-change", () => {
      const shown = this.context.find<HTMLElement>(
        ".odr-sheet.odr-page-current",
      );
      const left = this.editors.all.find(
        (editor) => editor.isOpen() && editor.sheet.table !== shown,
      );
      if (shown !== null && left !== undefined) {
        left.finish();
        // the commit selects its cell, and with it the sheet left
        this.parts.sheets!.activate(shown);
      }
    });
    const tables = this.context.findAll<HTMLElement>(".odr-sheet");
    this.sheets.bindSheets(tables);

    /// Loads the evaluator the page carries, which an edit or `enable` does
    /// too. Resolves to whether the page computes its formula cells.
    this.api.editing.loadFormulas = () =>
      Promise.all(this.editors.all.map((editor) => editor.loadFormulas())).then(
        (loaded) => loaded.includes(true),
      );
    /// Merged into what is set, on every sheet; an unknown key throws.
    this.api.editing.setSheetOptions = this.sheets.setSheetOptions;
    this.api.editing.getSheetOptions = this.editors.onActive("getOptions");
    /// The lock on the cell at (@p column, @p row), or null where it has none.
    this.parts.editing.lockAt = this.editors.onActive("lockAt");
    /// Whether the cell at (@p column, @p row) refuses a write, which is also
    /// what tells the host.
    this.parts.editing.refuseAt = this.editors.onActive("refuseAt");
    /// Opens the editor over a cell, as a double click does.
    this.parts.editing.editAt = this.editors.onActive("editAt");

    this.parts.editing.attach({
      finish: this.editors.onEach("finish"),
      /// What an open editor holds, which the log takes once it closes.
      pending: () =>
        ([] as Op[]).concat(
          ...this.editors.all.map((editor) => editor.pending()),
        ),
      // A cell nothing can commit must keep no overlay open over it.
      disable: this.editors.onEach("close"),
      operations: () => coalesced(this.history.entries, null, new WeakMap()),
      canUndo: () => this.history.entries.length > this.history.floor,
      canRedo: () => this.history.undone.length > 0,
      /// Takes the last step back, on whichever sheet; false where there is
      /// none.
      undo: () => {
        if (this.history.entries.length <= this.history.floor) {
          return false;
        }
        const entry = this.history.entries[this.history.entries.length - 1];
        const inverse = this.history.connected
          ? this.parts.editing.inverseOf(entry.ops, this.history.invertOp)
          : [];
        if (inverse === null) {
          this.parts.editing.refuse("unsupportedEdit", { sheet: entry.sheet });
          return false;
        }
        this.history.entries.pop();
        this.history.undone.push(entry);
        entry.replay(entry.undo);
        this.history.sent.remember(
          this.parts.editing.submit(inverse),
          inverse,
          () => {
            this.history.undone.splice(
              this.history.undone.lastIndexOf(entry),
              1,
            );
            this.history.entries.push(entry);
            entry.redo();
          },
        );
        return true;
      },
      redo: () => {
        if (this.history.undone.length === 0) {
          return false;
        }
        const entry = this.history.undone.pop()!;
        this.history.entries.push(entry);
        entry.replay(entry.redo);
        this.history.sent.remember(
          this.parts.editing.submit(entry.ops),
          entry.ops,
          () => {
            this.history.entries.splice(
              this.history.entries.lastIndexOf(entry),
              1,
            );
            this.history.undone.push(entry);
            entry.undo();
          },
        );
        return true;
      },
      strokes: this.strokes.calls,
      connect: (id) => {
        this.history.connected = true;
        this.history.client = id;
        if (this.history.undone.length > 0) {
          // what they drew has another client's id
          this.history.undone = [];
          this.parts.editing.changed();
        }
        this.history.sent.clear();
      },
      disconnect: () => {
        this.history.connected = false;
        this.history.sent.clear();
      },
      acknowledged: this.history.sent.acknowledged,
      applyRemote: this.remote.applyRemote,
      presence: () => this.editors.active().presence(),
      resolveSelection: (selection: CellSelection) => {
        const editor =
          selection.sheet === undefined
            ? null
            : this.editors.editorOf(selection.sheet);
        return editor === null ? null : editor.resolveSelection(selection);
      },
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
      format: this.editors.onActive("format"),
      toggle: this.editors.onActive("toggle"),
      insertRows: this.editors.onActive("insertRows"),
      deleteRows: this.editors.onActive("deleteRows"),
      insertColumns: this.editors.onActive("insertColumns"),
      deleteColumns: this.editors.onActive("deleteColumns"),
      enable: this.editors.onEach("enable"),
      committed: () => {
        this.editors.onEach("takeGiven")();
        // every sheet reads the log it saved, then it goes, then the marks
        this.editors.all.forEach((editor) => {
          editor.committed();
        });
        this.history.entries = [];
        this.history.undone = [];
        this.history.floor = 0;
        this.editors.repaintAll();
      },
    });
  }
}
