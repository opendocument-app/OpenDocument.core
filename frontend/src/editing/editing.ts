// `odr.editing`: the editing mode, generic over the formats. A format's editor
// attaches to it. See `docs/design/editing.md` decisions 9 to 12.

import { odr } from "../odr.ts";
import { automaticColor, documentColors } from "./colors.ts";
import { connection } from "./connection.ts";
import {
  ask,
  changed,
  delegate,
  editors,
  operations,
  tell,
} from "./editors.ts";
import { fire, refuse } from "./host.ts";
import { disable, editable, editing, enable } from "./mode.ts";
import { loadModule, runsModule } from "./module.ts";
import { getTool, setPen, setTool, strokes } from "./pen.ts";
import { follow, listPeers, movePeers, schedulePresence } from "./presence.ts";
import { inverseOf, sentLog } from "./sent-log.ts";
import { connect, disconnect, receive, submit } from "./streaming.ts";
import { strokeFrame } from "./strokes.ts";
import { characterOffset, insertedText, textDifference } from "./text.ts";

const body = document.body;

odr.editing = {
  sentLog(invert, apply) {
    return sentLog(invert, apply, movePeers);
  },
  inverseOf,
  insertedText,
  automaticColor,
  textDifference,
  characterOffset,
  enable,
  disable,
  isEnabled() {
    return editing;
  },
  /// Whether `enable` would succeed.
  isEditable() {
    return editable;
  },
  /// What an empty frame on a slide or drawing page shows while editing,
  /// "Add text" until `HtmlConfig` or a host says otherwise; an empty string
  /// shows nothing.
  setFramePrompt(text) {
    body.style.setProperty("--odr-frame-prompt", JSON.stringify(String(text)));
  },
  /// `paragraph` or `document`, as `<body>` states it. Read per edit, so a
  /// host can widen it without a render.
  scope() {
    return body.getAttribute("data-odr-editing-scope") === "paragraph"
      ? "paragraph"
      : "document";
  },

  /// Registers an editor; only `operations` is required. Its `supports` says
  /// which of its gestures this page has no use for.
  attach(editor) {
    editors.push(editor);
    if (editing && typeof editor.enable === "function") {
      editor.enable();
    }
  },

  documentColors,

  /// Whether this page takes @p gesture, the name of a call below, such as
  /// `"format"` or `"insertTextBox"`. What is selected can still refuse it.
  supports(gesture) {
    if (!editable) {
      return false;
    }
    if (gesture === "setTool") {
      return strokes() !== null && strokes()!.offered();
    }
    for (let i = editors.length - 1; i >= 0; --i) {
      if (typeof editors[i][gesture] === "function") {
        return !editors[i].supports || editors[i].supports!(gesture);
      }
    }
    return false;
  },

  /// The keys `format` takes here; empty where none.
  formats() {
    if (editable) {
      for (let i = editors.length - 1; i >= 0; --i) {
        if (typeof editors[i].formats === "function") {
          return editors[i].formats!();
        }
      }
    }
    return [];
  },

  /// Formats the selection in a `FormatStyle` of `page-api.d.ts`; false if
  /// refused.
  format(style) {
    return delegate("format", style);
  },

  /// Moves the selected paragraphs half an inch in, or `out`; items of a
  /// list a level. False where refused.
  shiftIndent(out) {
    return delegate("shiftIndent", out === true);
  },

  /// Flips a `ToggleProperty` on the selection; a mixed one turns on. On a
  /// collapsed caret at a word boundary the mark waits for the next typed
  /// text, and `onSelectionChange` shows it meanwhile.
  toggle(property) {
    return delegate("toggle", property);
  },

  /// Inserts as many rows as the selection spans, `"above"` it (the
  /// default) or `"below"` it. False where refused.
  insertRows(where) {
    return delegate("insertRows", where);
  },

  /// The names of the layouts `insertSlide` counts; empty where none.
  slideLayouts() {
    return Array.from(
      document.querySelectorAll("template.odr-slide-template"),
      (template) => template.getAttribute("data-odr-name")!,
    );
  },

  /// Inserts a slide of the `layout`-th layout (0) at `index`, else after
  /// the selected slide, else last. False where refused.
  insertSlide(request) {
    return delegate("insertSlide", request || {});
  },

  /// Inserts a text box on the `page`-th page, else the selected one, else
  /// the current one; `x`, `y`, `width`, `height` in cm, mm, in, pt, pc or
  /// px, or none of them for the middle of the page. False where refused.
  insertTextBox(request) {
    return delegate("insertTextBox", request || {});
  },

  /// Inserts a picture: `data` base64 of at most 10 MiB, `type`
  /// `image/png`, `image/jpeg` or `image/gif`, `width` and `height` as
  /// `insertTextBox` takes them. On a slide or drawing page it goes on the
  /// `page`-th page, else the selected one, at `x` and `y`, else in the
  /// middle; in text, at the caret. False where refused.
  insertImage(request) {
    return delegate("insertImage", request || {});
  },

  /// Arms "pen", which draws on the pages, or "eraser", which takes each
  /// drawn line it touches whole, the file's too; null for neither. A line,
  /// and what one pass erases, is one undo step. False where refused, as for
  /// a document without pages.
  setTool(next) {
    return setTool(next === undefined ? null : next);
  },
  getTool,
  /// What the pen draws with: `color` as `#rrggbb` (`#1a73e8`) and `width`,
  /// a CSS length in a fixed unit (`2pt`); one left out stays. False, and
  /// nothing changed, where it is neither.
  setPen,
  strokeFrame,

  /// Inserts a comment holding `text`, one line without tabs, by `author`,
  /// dated now, at the caret of a text page, or after what is selected.
  /// Its text then edits in its popover; the selection or Backspace takes
  /// it away. False where refused.
  insertComment(request) {
    return delegate("insertComment", request || {});
  },

  /// Inserts a table of `rows` by `columns` (2 by 2) at the caret in the
  /// body: before the paragraph the caret opens, else splitting it there.
  /// False where refused.
  insertTable(request) {
    return delegate("insertTable", request || {});
  },

  /// Inserts `count` (1) rows above the caret's cell, below it with
  /// `after`. A merge the new rows fall into grows over them. False where
  /// refused.
  insertTableRow(request) {
    return delegate("insertTableRow", request || {});
  },

  /// Removes the rows the caret's cell spans; refused where a merge starts
  /// in them and reaches past, or they are all the table has. A delete
  /// cannot be taken back once the page is connected.
  removeTableRow() {
    return delegate("removeTableRow");
  },

  /// `insertTableRow` for columns, left of the caret's cell or right of it
  /// with `after`.
  insertTableColumn(request) {
    return delegate("insertTableColumn", request || {});
  },

  /// `removeTableRow` for columns.
  removeTableColumn() {
    return delegate("removeTableColumn");
  },

  /// Removes the `page`-th slide, else the selected one, else the current
  /// one. False where refused.
  removeSlide(request) {
    return delegate("removeSlide", request || {});
  },

  /// Puts the `page`-th slide, else the selected one, else the current one,
  /// at `index` among the slides, counted after the move, or `by` places
  /// from where it is, negative towards the first. False where refused.
  moveSlide(request) {
    return delegate("moveSlide", request || {});
  },

  /// The index of the slide that `removeSlide`, `moveSlide` and
  /// `insertSlide` take without one: the selected one while any of it is in
  /// the viewport, else the current one. Null where there is none.
  currentSlide() {
    for (let i = editors.length - 1; i >= 0; --i) {
      if (typeof editors[i].currentSlide === "function") {
        return editors[i].currentSlide!();
      }
    }
    return null;
  },

  /// Removes the table the caret is in, with the frame it is all of. False
  /// where refused.
  removeTable() {
    return delegate("removeTable", {});
  },

  /// The names of the workbook's sheets, in order; empty where the page does
  /// not hold them all.
  sheetNames() {
    return document.querySelector("template.odr-sheet-template") === null
      ? []
      : Array.from(document.querySelectorAll(".odr-sheet"), (sheet) =>
          sheet.getAttribute("data-odr-sheet-name")!,
        );
  },

  /// Inserts an empty sheet at `index`, else after the one shown, named
  /// `name`, else by its number. False where refused.
  insertSheet(request) {
    return delegate("insertSheet", request || {});
  },

  /// Removes the `sheet`-th sheet, else the one shown. False where refused.
  removeSheet(request) {
    return delegate("removeSheet", request || {});
  },

  /// Puts the `sheet`-th sheet, else the one shown, at `index` among the
  /// sheets, counted after the move. False where refused.
  moveSheet(request) {
    return delegate("moveSheet", request || {});
  },

  /// Removes the rows the selection spans. False where refused.
  deleteRows() {
    return delegate("deleteRows");
  },

  /// Inserts as many columns as the selection spans, `"left"` of it (the
  /// default) or `"right"` of it. False where refused.
  insertColumns(where) {
    return delegate("insertColumns", where);
  },

  /// Removes the columns the selection spans. False where refused.
  deleteColumns() {
    return delegate("deleteColumns");
  },

  /// The style the selection shows, a key per property the covered runs

  /// agree on; raised by an editor as the selection moves.
  selectionChanged(style) {
    fire("onSelectionChange", style);
  },

  refuse,

  /// The cells the edits so far left computing an old input. Raised
  /// whenever the set changes, which an undo does too.
  stale(detail) {
    fire("onCellsStale", detail);
  },

  /// The log a host's save button reads; an editor calls it when its log
  /// moved.
  changed,

  /// The envelope a host hands to `Document::edit` before saving. The
  /// version is what the library takes; a check page asserts it, because
  /// nothing else here would notice the two drifting apart.
  getOperations() {
    let ops = operations();
    editors.forEach((editor) => {
      if (editor.pending !== undefined) {
        ops = ops.concat(editor.pending());
      }
    });
    return JSON.stringify({ version: 3, ops });
  },

  /// False where no editor has an edit to take back.
  undo() {
    return ask("undo");
  },
  redo() {
    return ask("redo");
  },

  /// The host saved: every editor's log resets and undo starts over.
  committed() {
    tell("committed");
    odr.editing.changed();
  },

  /// Streams every local transaction to @p host's `submit` as the page
  /// applies it, instead of only recording it. Without a `submit` it goes
  /// to `odr.onTransaction`, and a presence update to `odr.onPresence`,
  /// which the host bridge carries as `transaction` and `presence`
  /// messages. `client` names this page's created ids,
  /// `revision` is the session's revision the page was rendered at.
  connect,

  /// Called by an editor whose selection moved where the browser's does
  /// not follow, as a sheet's pin: a host hears of it as of any other.
  selectionMoved() {
    schedulePresence();
  },

  /// The other participants a host told of, `{client, name, color,
  /// selection}`, their selections where this page shows them now.
  peers: listPeers,

  /// Keeps @p client's selection in view as it moves; null stops.
  follow,

  /// Whether the page computes with its wasm module: false where it carries
  /// none, or where the browser is older than Chrome 74.
  hasModule: runsModule,

  /// The page's wasm module, which holds the formula evaluator and the op
  /// transform: a promise, loaded on first ask, or null where
  /// `hasModule()` is false.
  module: loadModule,

  /// Goes back to recording only; what is still unanswered stays applied.
  disconnect,

  isConnected() {
    return connection !== null;
  },

  /// The revision of the session the page last heard of.
  revision() {
    return connection === null ? null : connection.revision;
  },

  /// Called by an editor with the ops of a step it applied; answers the id
  /// of the transaction they travel in, null where nothing is connected.
  submit,

  /// What the host pushes, as an object or its JSON: `ack` of the
  /// transaction in flight with the session's revision, `refuse` of it, or
  /// a `transaction` another participant made. False for one the page
  /// cannot take, which ends the connection.
  receive,
};

if (body.hasAttribute("data-odr-frame-prompt")) {
  odr.editing.setFramePrompt(body.getAttribute("data-odr-frame-prompt")!);
}

/// The name the apps and the wasm package call. Same envelope.
odr.generateDiff = function () {
  return odr.editing.getOperations();
};

/// The undo chord. A form field keeps its own text undo, and a key no editor
/// took is left to the browser.
function chordKey(event: KeyboardEvent) {
  if (!editing || event.altKey || !(event.ctrlKey || event.metaKey)) {
    return;
  }
  const target = event.target as Element | null;
  if (target && /^(INPUT|TEXTAREA|SELECT)$/.test(target.tagName)) {
    return;
  }
  const chord = event.key.toLowerCase();
  if (chord !== "z" && chord !== "y") {
    return;
  }
  const taken =
    chord === "y" || event.shiftKey ? odr.editing.redo() : odr.editing.undo();
  if (taken) {
    event.stopPropagation();
    event.preventDefault();
  }
}

if (odr.takesKeys("shortcuts")) {
  document.addEventListener("keydown", chordKey, true);
}
