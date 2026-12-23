// The sheet's editor, attached to `odr.editing`: the cell overlay, the locks,
// the `setCell` and `setCellStyle` ops. The mode itself is `editing`'s.
// Every sheet of the page gets an editor of `sheet.ts` to itself. One
// history holds the steps of all of them in the order taken, because an op on
// one sheet can move what a formula on another names
// (`spreadsheet-editing.md`).

import type { CellSelection } from "../../page-api";
import { odr } from "../odr.ts";
import type { Op } from "../odr.ts";
import {
  active,
  editorOf,
  editors,
  onActive,
  onEach,
  repaintAll,
} from "./editors.ts";
import { coalesced, inverseOf } from "./ops.ts";
import { applyRemote, rollback } from "./remote.ts";
import { share, shared } from "./shared.ts";
import {
  bindSheets,
  setSheetOptions,
  sheetGesture,
  takesSheetOps,
} from "./sheets.ts";
import { strokes } from "./strokes.ts";

/// The op that takes @p op back, null for one that has none, or one in
/// `partial`, which does not say what it held.
function invertOp(op: Op): Op | null {
  return shared.partial.has(op) ? null : inverseOf(op);
}

function start() {
  const tables = document.querySelectorAll<HTMLElement>(".odr-sheet");
  if (tables.length === 0) {
    return;
  }
  share(odr.editing.sentLog(invertOp, applyRemote));
  bindSheets(tables);

  /// Loads the evaluator the page carries, which an edit or `enable` does
  /// too. Resolves to whether the page computes its formula cells.
  odr.editing.loadFormulas = function () {
    return Promise.all(editors.map((editor) => editor.loadFormulas())).then(
      (loaded) => loaded.indexOf(true) !== -1,
    );
  };
  /// Merged into what is set, on every sheet; an unknown key throws.
  odr.editing.setSheetOptions = setSheetOptions;
  odr.editing.getSheetOptions = onActive("getOptions");
  /// The lock on the cell at (@p column, @p row), or null where it has none.
  odr.editing.lockAt = onActive("lockAt");
  /// Whether the cell at (@p column, @p row) refuses a write, which is also
  /// what tells the host.
  odr.editing.refuseAt = onActive("refuseAt");
  /// Opens the editor over a cell, as a double click does.
  odr.editing.editAt = onActive("editAt");

  odr.editing.attach({
    finish: onEach("finish"),
    /// What an open editor holds, which the log takes once it closes.
    pending() {
      return ([] as Op[]).concat(...editors.map((editor) => editor.pending()));
    },
    // A cell nothing can commit must keep no overlay open over it.
    disable: onEach("close"),
    operations() {
      return coalesced(shared.history, null, new WeakMap());
    },
    canUndo() {
      return shared.history.length > shared.floor;
    },
    canRedo() {
      return shared.undone.length > 0;
    },
    /// Takes the last step back, on whichever sheet; false where there is
    /// none.
    undo() {
      if (shared.history.length <= shared.floor) {
        return false;
      }
      const entry = shared.history[shared.history.length - 1];
      const inverse = shared.connected
        ? odr.editing.inverseOf(entry.ops, invertOp)
        : [];
      if (inverse === null) {
        odr.editing.refuse("unsupportedEdit", { sheet: entry.sheet });
        return false;
      }
      shared.history.pop();
      shared.undone.push(entry);
      entry.replay(entry.undo);
      shared.sent.remember(odr.editing.submit(inverse), inverse, () => {
        shared.undone.splice(shared.undone.lastIndexOf(entry), 1);
        shared.history.push(entry);
        entry.redo();
      });
      return true;
    },
    redo() {
      if (shared.undone.length === 0) {
        return false;
      }
      const entry = shared.undone.pop()!;
      shared.history.push(entry);
      entry.replay(entry.redo);
      shared.sent.remember(odr.editing.submit(entry.ops), entry.ops, () => {
        shared.history.splice(shared.history.lastIndexOf(entry), 1);
        shared.undone.push(entry);
        entry.undo();
      });
      return true;
    },
    strokes,
    connect(id) {
      shared.connected = true;
      shared.client = id;
      if (shared.undone.length > 0) {
        // what they drew has another client's id
        shared.undone = [];
        odr.editing.changed();
      }
      shared.sent.clear();
    },
    disconnect() {
      shared.connected = false;
      shared.sent.clear();
    },
    acknowledged: shared.sent.acknowledged,
    applyRemote,
    presence() {
      return active().presence();
    },
    resolveSelection(selection: CellSelection) {
      const editor =
        selection.sheet === undefined ? null : editorOf(selection.sheet);
      return editor === null ? null : editor.resolveSelection(selection);
    },
    rebase: shared.sent.rebase,
    rollback,
    insertSheet: sheetGesture("insertSheet"),
    removeSheet: sheetGesture("removeSheet"),
    moveSheet: sheetGesture("moveSheet"),
    formats() {
      return document.body.getAttribute("data-odr-sheet-styles") === "false"
        ? []
        : [
            "bold",
            "italic",
            "underline",
            "strikethrough",
            "color",
            "fill",
            "size",
            "align",
          ];
    },
    supports(gesture) {
      if (/Sheet$/.test(gesture)) {
        return takesSheetOps();
      }
      return (
        (gesture !== "format" && gesture !== "toggle") ||
        document.body.getAttribute("data-odr-sheet-styles") !== "false"
      );
    },
    format: onActive("format"),
    toggle: onActive("toggle"),
    insertRows: onActive("insertRows"),
    deleteRows: onActive("deleteRows"),
    insertColumns: onActive("insertColumns"),
    deleteColumns: onActive("deleteColumns"),
    enable: onEach("enable"),
    committed() {
      onEach("takeGiven")();
      // every sheet reads the log it saved, then it goes, then the marks
      editors.forEach((editor) => {
        editor.committed();
      });
      shared.history = [];
      shared.undone = [];
      shared.floor = 0;
      repaintAll();
    },
  });
}

start();
