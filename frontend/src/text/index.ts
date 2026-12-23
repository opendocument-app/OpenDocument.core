// The plain-text editor, which attaches to `odr.editing` like every other
// format's. See `docs/design/txt-editing.md`.

import { odr } from "../odr.ts";
import type { FileTextSelection } from "../../page-api";
import { TextEditor } from "./editor.ts";

let textBody: HTMLElement | null;
let editor: TextEditor;
// the text the file holds, which `setContent` replaces: read when editing
// starts, and again at every save
let base: string | null = null;

function start() {
  textBody = document.querySelector(".odr-text-body");
  if (!textBody) {
    return;
  }
  editor = new TextEditor(textBody);

  odr.editing.attach({
    enable() {
      if (base === null) {
        base = editor.lines.text();
      }
      textBody!.setAttribute("contenteditable", "true");
    },
    disable() {
      editor.recordWritten();
      textBody!.removeAttribute("contenteditable");
    },
    /// One operation or none: a plain file's content is the whole of it.
    operations() {
      if (editor.past.length === 0 && !editor.composed()) {
        return [];
      }
      return [{ op: "setContent", from: base, text: editor.lines.text() }];
    },
    canUndo() {
      return editor.past.length > 0 || editor.composed();
    },
    canRedo() {
      return editor.future.length > 0;
    },
    undo() {
      return editor.undo();
    },
    redo() {
      return editor.redo();
    },
    committed() {
      base = editor.lines.text();
      editor.past = [];
      editor.future = [];
      if (editor.unrecorded !== null) {
        editor.unrecorded = base;
      }
    },
    settle() {
      editor.recordWritten();
    },
    connect() {
      editor.sent.clear();
    },
    disconnect() {
      editor.sent.clear();
    },
    acknowledged: editor.sent.acknowledged,
    applyRemote(ops) {
      return editor.applyOps(ops);
    },
    presence() {
      return editor.presence();
    },
    resolveSelection(selection: FileTextSelection) {
      return editor.shownSelection(selection);
    },
    rebase: editor.sent.rebase,
    rollback(transactions) {
      const taken = editor.sent.rollback(transactions);
      odr.editing.changed();
      return taken;
    },
  });
}

start();
