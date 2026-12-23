// What the editor offers `odr.editing`.

import { odr } from "../odr.ts";
import type { ShownSelection } from "../odr.ts";
import type { EditGesture, EditSelection, FormatKey } from "../../page-api";
import { rangeOf } from "./caret.ts";
import { insertComment } from "./comments.ts";
import { finishComposition, recordWritten } from "./composition.ts";
import {
  format,
  paragraphKeys,
  properties,
  reportSelection,
  shiftIndent,
  toggle,
} from "./format.ts";
import {
  markActiveFrame,
  markFrames,
  markSelectedFrame,
  onChunkFilled,
  onFrameDown,
  onHandleDown,
} from "./frames.ts";
import { done, operations, redo, sent, undo, undone } from "./history.ts";
import { listenToInput } from "./input.ts";
import { onEscape, onTab } from "./keys.ts";
import { dropPending } from "./marks.ts";
import { offers, pages, root, withView } from "./model.ts";
import { insertPicture } from "./pictures.ts";
import { precedes, presence, shownSelection } from "./presence.ts";
import { applyRemote } from "./remote.ts";
import {
  currentSlide,
  insertSlide,
  insertTextBox,
  moveSlide,
  removeSlide,
} from "./slides.ts";
import { state } from "./state.ts";
import { strokes } from "./strokes.ts";
import { insertTable, removeTable, tableGesture } from "./table-gestures.ts";

function onSelectionChange() {
  reportSelection(false);
  markActiveFrame();
  markSelectedFrame();
}

function listen() {
  document.addEventListener("selectionchange", onSelectionChange);
  root.addEventListener("pointerdown", onHandleDown);
  document.addEventListener("keydown", onEscape);
  root.addEventListener("mousedown", onFrameDown);
  document.addEventListener("keydown", onTab);
  document.addEventListener("odr-chunk-filled", onChunkFilled);
  listenToInput();
}

function start() {
  // A view with no addressed page, paragraph or run is not this editor's: a
  // sheet's editing is an overlay, and its cells state no id. A new document
  // has one empty paragraph and no run, and a new drawing only its page.
  if (
    document.querySelector(
      ".odr-pages > [data-odr-page], x-p[data-odr-id], x-s[data-odr-id], " +
        "template.odr-text-box-template",
    ) === null
  ) {
    return;
  }

  listen();
  odr.editing.attach({
    enable() {
      root.setAttribute("contenteditable", "true");
      markFrames();
      markActiveFrame();
    },
    disable() {
      finishComposition();
      dropPending();
      root.removeAttribute("contenteditable");
      markActiveFrame();
      markSelectedFrame();
    },
    operations,
    connect(id: number) {
      state.client = id;
      sent.clear();
      if (undone.length > 0) {
        undone.length = 0;
        // a host shows whether there is a redo
        odr.editing.changed();
      }
    },
    applyRemote,
    presence,
    precedes,
    resolveSelection: shownSelection as (
      selection: EditSelection,
    ) => ShownSelection,
    /// Records what an open composition wrote, so it is a step of its own
    /// before the page takes an answer or another participant's edit.
    settle() {
      finishComposition();
      recordWritten();
    },
    disconnect() {
      sent.clear();
    },
    acknowledged: sent.acknowledged,
    rebase: sent.rebase,
    rollback(transactions) {
      dropPending();
      const taken = sent.rollback(transactions);
      markFrames();
      return taken;
    },
    formats() {
      return (properties as FormatKey[])
        .concat(paragraphKeys)
        .filter((key) => offers("data-odr-formats", key));
    },
    shiftIndent,
    strokes,
    supports(gesture) {
      if (gesture === "shiftIndent") {
        return (
          offers("data-odr-formats", "indent") ||
          offers("data-odr-formats", "level")
        );
      }
      const needs = (
        {
          insertTextBox: "template.odr-text-box-template",
          insertSlide: "template.odr-slide-template",
          removeSlide: "template.odr-slide-template",
          moveSlide: "template.odr-slide-template",
        } as Partial<Record<EditGesture, string>>
      )[gesture];
      // what `data-odr-inserts` names it, null where every file takes it
      const inserts = (
        {
          insertTable: "table",
          insertTableRow: "table",
          removeTableRow: "table",
          insertTableColumn: "table",
          removeTableColumn: "table",
          insertComment: "comment",
          insertImage: "picture",
          removeTable: null,
        } as Partial<Record<EditGesture, string | null>>
      )[gesture];
      if (needs === undefined && inserts === undefined) {
        return true;
      }
      if (odr.editing.scope() === "paragraph") {
        return false;
      }
      if (needs !== undefined) {
        return document.querySelector(needs) !== null;
      }
      // of these, a slide takes a picture only
      return (
        inserts === null ||
        (offers("data-odr-inserts", inserts!) &&
          (inserts === "picture" || pages().length === 0))
      );
    },
    insertSlide,
    insertTextBox,
    removeSlide,
    moveSlide,
    currentSlide,
    removeTable,
    insertTable(request) {
      finishComposition();
      return withView(() => {
        recordWritten();
        return insertTable(request || {});
      });
    },
    insertTableRow(request) {
      return tableGesture(true, true, request);
    },
    removeTableRow() {
      return tableGesture(true, false, {});
    },
    insertTableColumn(request) {
      return tableGesture(false, true, request);
    },
    removeTableColumn() {
      return tableGesture(false, false, {});
    },
    insertImage(request) {
      finishComposition();
      return withView(() => {
        recordWritten();
        return insertPicture(request || {});
      });
    },
    insertComment(request) {
      finishComposition();
      return withView(() => {
        recordWritten();
        return insertComment(request || {});
      });
    },
    format(style) {
      finishComposition();
      return withView(() => {
        recordWritten();
        return format(style, rangeOf({}));
      });
    },
    toggle(property) {
      finishComposition();
      return withView(() => {
        recordWritten();
        return toggle(property, rangeOf({}));
      });
    },
    canUndo() {
      return done.length > 0;
    },
    canRedo() {
      return undone.length > 0;
    },
    undo,
    redo,
    committed() {
      finishComposition();
      dropPending();
      done.length = 0;
      undone.length = 0;
    },
  });
}

start();
