// `odr.editing`: the editing mode, generic over the formats. A format's editor
// attaches to it. See `docs/design/editing.md` decisions 9 to 12.

import type { EditGesture, EditingScope } from "../../page-api";
import { loadModule, runsModule } from "./module.ts";
import { inverseOf, sentLog } from "./sent-log.ts";
import { strokeFrame } from "./strokes.ts";
import { characterOffset, insertedText, textDifference } from "./text.ts";
import { Installed } from "../lifecycle.ts";
import { Colors } from "./colors.ts";
import { Outbox } from "./outbox.ts";
import { Editors } from "./editors.ts";
import { HostCallbacks } from "./host-callbacks.ts";
import { Mode } from "./mode.ts";
import { Pen } from "./pen.ts";
import { Presence } from "./presence.ts";
import { Streaming } from "./streaming.ts";

export class Editing extends Installed {
  private readonly body = this.context.root;
  readonly colors = new Colors(this);
  readonly outbox = new Outbox(this);
  readonly editors = new Editors(this);
  readonly callbacks = new HostCallbacks(this);
  readonly mode = new Mode(this);
  readonly pen = new Pen(this);
  readonly presence = new Presence(this);
  readonly streaming = new Streaming(this);

  private readonly supportsIn = (gesture: EditGesture, scope: EditingScope) => {
    if (!this.mode.editable) {
      return false;
    }
    if (gesture === "setTool") {
      return this.pen.strokes()?.offered(scope) ?? false;
    }
    for (let i = this.editors.all.length - 1; i >= 0; --i) {
      const editor = this.editors.all[i];
      if (typeof editor[gesture] === "function") {
        return editor.supports?.(gesture, scope) ?? true;
      }
    }
    return false;
  };

  /// The undo chord. A form field keeps its own text undo, and a key no editor
  /// took is left to the browser.
  private readonly chordKey = (event: KeyboardEvent) => {
    if (
      !this.mode.editing ||
      event.altKey ||
      !(event.ctrlKey || event.metaKey)
    ) {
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
      chord === "y" || event.shiftKey
        ? this.api.editing.redo()
        : this.api.editing.undo();
    if (taken) {
      event.stopPropagation();
      event.preventDefault();
    }
  };

  start() {
    this.callbacks.start();
    this.pen.start();
    this.presence.start();
    this.context.own(() => {
      this.streaming.disconnect();
      this.mode.disable();
    });

    this.parts.editing = {
      sentLog: (invert, apply) =>
        sentLog(invert, apply, this.presence.movePeers),
      inverseOf,
      insertedText,
      automaticColor: this.colors.automaticColor,
      textDifference,
      characterOffset,
      supportsIn: this.supportsIn,
      /// Registers an editor; only `operations` is required. Its `supports` says
      /// which of its gestures this page has no use for.
      attach: (editor) => {
        this.editors.all.push(editor);
        if (this.mode.editing && typeof editor.enable === "function") {
          editor.enable();
        }
      },

      strokeFrame,

      /// The style the selection shows, a key per property the covered runs
      /// agree on; raised by an editor as the selection moves.
      selectionChanged: (style) => {
        this.callbacks.fire("onSelectionChange", style);
      },

      refuse: this.callbacks.refuse,

      /// The cells the edits so far left computing an old input. Raised
      /// whenever the set changes, which an undo does too.
      stale: (detail) => {
        this.callbacks.fire("onCellsStale", detail);
      },

      /// The log a host's save button reads; an editor calls it when its log
      /// moved.
      changed: this.editors.changed,

      /// Called by an editor whose selection moved where the browser's does
      /// not follow, as a sheet's pin: a host hears of it as of any other.
      selectionMoved: () => {
        this.presence.schedulePresence();
      },

      /// Whether the page computes with its wasm module: false where it carries
      /// none, or where the browser is older than Chrome 74.
      hasModule: runsModule,

      /// The page's wasm module, which holds the formula evaluator and the op
      /// transform: a promise, loaded on first ask, or null where
      /// `hasModule()` is false.
      module: loadModule,

      /// Called by an editor with the ops of a step it applied; answers the id
      /// of the transaction they travel in, null where nothing is connected.
      submit: this.streaming.submit,
    };

    this.api.editing = {
      enable: this.mode.enable,
      disable: this.mode.disable,
      isEnabled: () => this.mode.editing,
      hasCaret: () => this.mode.editing && this.editors.ask("hasCaret"),
      /// Whether `enable` would succeed.
      isEditable: () => this.mode.editable,
      /// What an empty frame on a slide or drawing page shows while editing,
      /// "Add text" until `HtmlConfig` or a host says otherwise; an empty string
      /// shows nothing.
      setFramePrompt: (text) => {
        this.context.setStyle(
          this.body,
          "--odr-frame-prompt",
          JSON.stringify(String(text)),
        );
      },
      /// `paragraph` or `document`, as `<body>` states it. Read per edit, so a
      /// host can widen it without a render.
      scope: () =>
        this.body.getAttribute("data-odr-editing-scope") === "paragraph"
          ? "paragraph"
          : "document",

      documentColors: this.colors.documentColors,

      /// Whether this page takes @p gesture, the name of a call below, such as
      /// `"format"` or `"insertTextBox"`. What is selected can still refuse it.
      supports: (gesture) => this.supportsIn(gesture, this.api.editing.scope()),

      /// The keys `format` takes here; empty where none.
      formats: () => {
        if (this.mode.editable) {
          for (let i = this.editors.all.length - 1; i >= 0; --i) {
            if (typeof this.editors.all[i].formats === "function") {
              return this.editors.all[i].formats!();
            }
          }
        }
        return [];
      },

      /// Formats the selection in a `FormatStyle` of `page-api.d.ts`; false if
      /// refused.
      format: (style) => this.editors.delegate("format", style),

      /// Moves the selected paragraphs half an inch in, or `out`; items of a
      /// list a level. False where refused.
      shiftIndent: (out) => this.editors.delegate("shiftIndent", out === true),

      /// Flips a `ToggleProperty` on the selection; a mixed one turns on. On a
      /// collapsed caret at a word boundary the mark waits for the next typed
      /// text, and `onSelectionChange` shows it meanwhile.
      toggle: (property) => this.editors.delegate("toggle", property),

      /// Inserts as many rows as the selection spans, `"above"` it (the
      /// default) or `"below"` it. False where refused.
      insertRows: (where) => this.editors.delegate("insertRows", where),

      /// The names of the layouts `insertSlide` counts; empty where none.
      slideLayouts: () =>
        Array.from(
          this.context.findAll("template.odr-slide-template"),
          (template) => template.getAttribute("data-odr-name")!,
        ),

      /// The index of the layout a new slide usually has; null where the file
      /// has none of that kind.
      usualSlideLayout: () => {
        const at = this.context
          .findAll("template.odr-slide-template")
          .findIndex((template) => template.hasAttribute("data-odr-usual"));
        return at < 0 ? null : at;
      },

      /// Inserts a slide of the `layout`-th layout (0) at `index`, else after
      /// the selected slide, else last. False where refused.
      insertSlide: (request) =>
        this.editors.delegate("insertSlide", request ?? {}),

      /// Inserts a text box on the `page`-th page, else the selected one, else
      /// the current one; `x`, `y`, `width`, `height` in cm, mm, in, pt, pc or
      /// px, or none of them for the middle of the page. False where refused.
      insertTextBox: (request) =>
        this.editors.delegate("insertTextBox", request ?? {}),

      /// Puts `text` in place of the selection, or `html`, the same with its
      /// formatting, where the page can show it. False where refused.
      paste: (request) => this.editors.delegate("paste", request ?? {}),

      /// Inserts a picture: `data` base64 of at most 10 MiB, `type`
      /// `image/png`, `image/jpeg` or `image/gif`, `width` and `height` as
      /// `insertTextBox` takes them, or left out. On a slide or drawing page it
      /// goes on the `page`-th page, else the selected one, at `x` and `y`,
      /// else in the middle; in text, at the caret. False where refused.
      insertImage: (request) =>
        this.editors.delegate("insertImage", request || {}),

      /// Arms "pen", which draws on the pages, or "eraser", which takes each
      /// drawn line it touches whole, the file's too; null for neither. A line,
      /// and what one pass erases, is one undo step. False where refused, as for
      /// a document without pages.
      setTool: (next) => this.pen.setTool(next === undefined ? null : next),
      getTool: this.pen.getTool,
      /// What the pen draws with: `color` as `#rrggbb` (`#1a73e8`) and `width`,
      /// a CSS length in a fixed unit (`2pt`); one left out stays. False, and
      /// nothing changed, where it is neither.
      setPen: this.pen.setPen,

      /// Inserts a comment holding `text`, made one line, by `author`,
      /// dated now, at the caret of a text page, or after what is selected.
      /// Its text then edits in its popover; the selection or Backspace takes
      /// it away. False where refused.
      insertComment: (request) =>
        this.editors.delegate("insertComment", request ?? {}),

      /// Inserts a table of `rows` by `columns` (2 by 2) at the caret in the
      /// body: before the paragraph the caret opens, else splitting it there.
      /// False where refused.
      insertTable: (request) =>
        this.editors.delegate("insertTable", request ?? {}),

      /// Inserts `count` (1) rows above the caret's cell, below it with
      /// `after`. A merge the new rows fall into grows over them. False where
      /// refused.
      insertTableRow: (request) =>
        this.editors.delegate("insertTableRow", request ?? {}),

      /// Removes the rows the caret's cell spans; refused where a merge starts
      /// in them and reaches past, or they are all the table has. A delete
      /// cannot be taken back once the page is connected.
      removeTableRow: () => this.editors.delegate("removeTableRow"),

      /// `insertTableRow` for columns, left of the caret's cell or right of it
      /// with `after`.
      insertTableColumn: (request) =>
        this.editors.delegate("insertTableColumn", request ?? {}),

      /// `removeTableRow` for columns.
      removeTableColumn: () => this.editors.delegate("removeTableColumn"),

      /// Removes the `page`-th slide, or each of a list, else the selected one,
      /// else the current one. False where refused.
      removeSlide: (request) =>
        this.editors.delegate("removeSlide", request ?? {}),

      /// Puts the `page`-th slide, else the selected one, else the current one,
      /// at `index` among the slides, counted after the move, or `by` places
      /// from where it is, negative towards the first. A list of pages lands
      /// together, its first slide there. False where refused.
      moveSlide: (request) => this.editors.delegate("moveSlide", request || {}),

      /// The index of the slide that `removeSlide`, `moveSlide` and
      /// `insertSlide` take without one: the selected one while any of it is in
      /// the viewport, else the current one. Null where there is none.
      currentSlide: () => {
        for (let i = this.editors.all.length - 1; i >= 0; --i) {
          if (typeof this.editors.all[i].currentSlide === "function") {
            return this.editors.all[i].currentSlide!();
          }
        }
        return null;
      },

      /// Removes the table the caret is in, with the frame it is all of. False
      /// where refused.
      removeTable: () => this.editors.delegate("removeTable", {}),

      /// The names of the workbook's sheets, in order; empty where the page does
      /// not hold them all.
      sheetNames: () =>
        this.context.find("template.odr-sheet-template") === null
          ? []
          : Array.from(this.context.findAll(".odr-sheet"), (sheet) =>
              sheet.getAttribute("data-odr-sheet-name")!,
            ),

      /// Inserts an empty sheet at `index`, else after the one shown, named
      /// `name`, else by its number. False where refused.
      insertSheet: (request) =>
        this.editors.delegate("insertSheet", request ?? {}),

      /// Removes the `sheet`-th sheet, else the one shown. False where refused.
      removeSheet: (request) =>
        this.editors.delegate("removeSheet", request ?? {}),

      /// Puts the `sheet`-th sheet, else the one shown, at `index` among the
      /// sheets, counted after the move. False where refused.
      moveSheet: (request) => this.editors.delegate("moveSheet", request || {}),

      /// Removes the rows the selection spans. False where refused.
      deleteRows: () => this.editors.delegate("deleteRows"),

      /// Inserts as many columns as the selection spans, `"left"` of it (the
      /// default) or `"right"` of it. False where refused.
      insertColumns: (where) => this.editors.delegate("insertColumns", where),

      /// Removes the columns the selection spans. False where refused.
      deleteColumns: () => this.editors.delegate("deleteColumns"),

      /// The envelope a host hands to `Document::edit` before saving. The
      /// version is what the library takes; a check page asserts it, because
      /// nothing else here would notice the two drifting apart.
      getOperations: () => {
        let ops = this.editors.operations();
        this.editors.all.forEach((editor) => {
          if (editor.pending !== undefined) {
            ops = ops.concat(editor.pending());
          }
        });
        return JSON.stringify({ version: 3, ops });
      },

      /// False where no editor has an edit to take back.
      undo: () => this.editors.ask("undo"),
      redo: () => this.editors.ask("redo"),

      /// The host saved: every editor's log resets and undo starts over.
      committed: () => {
        this.editors.tell("committed");
        this.parts.editing.changed();
      },

      /// `getOperations()` and `committed()` in one, so that nothing typed in
      /// between is dropped.
      takeOperations: () => {
        // an open composition would be recorded between the two
        this.editors.tell("settle");
        const operations = this.api.editing.getOperations();
        this.api.editing.committed();
        return operations;
      },

      /// Streams every local transaction to @p host's `submit` as the page
      /// applies it, instead of only recording it. Without a `submit` it goes
      /// to `odr.onTransaction`, and a presence update to `odr.onPresence`,
      /// which the host bridge carries as `transaction` and `presence`
      /// messages. `client` names this page's created ids,
      /// `revision` is the session's revision the page was rendered at.
      connect: this.streaming.connect,

      /// The other participants a host told of, `{client, name, color,
      /// selection}`, their selections where this page shows them now.
      peers: this.presence.listPeers,

      /// Keeps @p client's selection in view as it moves; null stops.
      follow: this.presence.follow,

      /// Goes back to recording only; what is still unanswered stays applied.
      disconnect: this.streaming.disconnect,

      isConnected: () => this.outbox.session !== null,

      /// The revision of the session the page last heard of.
      revision: () =>
        this.outbox.session === null ? null : this.outbox.session.revision,

      /// What the host pushes, as an object or its JSON: `ack` of the
      /// transaction in flight with the session's revision, `refuse` of it, or
      /// a `transaction` another participant made. False for one the page
      /// cannot take, which ends the connection.
      receive: this.streaming.receive,
    };

    if (this.body.hasAttribute("data-odr-frame-prompt")) {
      this.api.editing.setFramePrompt(
        this.body.getAttribute("data-odr-frame-prompt")!,
      );
    }

    /// The name the apps and the wasm package call. Same envelope.
    this.api.generateDiff = () => this.api.editing.getOperations();

    if (this.context.takesKeys("shortcuts")) {
      this.context.listenToKeys(this.chordKey, true);
    }
  }
}
