// `odr.editing`: the editing mode, generic over the formats. The editor of the
// format attaches to it. See `docs/design/editing.md` decisions 9 to 12.

import type { EditGesture, EditingScope, OdrEditing } from "../../page-api";
import { revealCaret } from "./caret-view.ts";
import { isFormField } from "../dom.ts";
import type { Editor } from "../odr.ts";
import { loadModule, runsModule } from "./module.ts";
import { inverseOf, sentLog } from "./session/sent-log.ts";
import { strokeFrame } from "./strokes.ts";
import { characterOffset, insertedText, textDifference } from "./text.ts";
import { Installed } from "../lifecycle.ts";
import { Colors } from "./colors.ts";
import { Outbox } from "./session/outbox.ts";
import { HostCallbacks } from "./host-callbacks.ts";
import { Mode } from "./mode.ts";
import { Pen } from "./pen.ts";
import { Presence } from "./session/presence.ts";
import { Streaming } from "./session/streaming.ts";

/// What a document may take, in the order a host hears of it.
const gestures: readonly EditGesture[] = [
  "format",
  "toggle",
  "shiftIndent",
  "paste",
  "insertTextBox",
  "insertImage",
  "setTool",
  "insertComment",
  "insertTable",
  "removeTable",
  "insertTableRow",
  "removeTableRow",
  "insertTableColumn",
  "removeTableColumn",
  "insertSlide",
  "removeSlide",
  "moveSlide",
  "insertRows",
  "deleteRows",
  "insertColumns",
  "deleteColumns",
  "insertSheet",
  "removeSheet",
  "moveSheet",
];

/// The editor's: the pen takes `setTool`.
type Delegated = Exclude<EditGesture, "setTool">;

export class Editing extends Installed {
  private readonly body = this.context.root;
  readonly colors = new Colors(this);
  readonly outbox = new Outbox(this);
  readonly callbacks = new HostCallbacks(this);
  readonly mode = new Mode(this);
  readonly pen = new Pen(this);
  readonly presence = new Presence(this);
  readonly streaming = new Streaming(this);

  /// The one of the format, null where the document has none.
  editor: Editor | null = null;

  private readonly supportsIn = (gesture: EditGesture, scope: EditingScope) => {
    if (!this.mode.editable) {
      return false;
    }
    if (gesture === "setTool") {
      return this.pen.strokes()?.offered(scope) ?? false;
    }
    return (
      typeof this.editor?.[gesture] === "function" &&
      (this.editor.supports?.(gesture, scope) ?? true)
    );
  };

  /// Hands each gesture to the editor, refusing one it does not have.
  private delegates() {
    const delegates = {} as Pick<OdrEditing, Delegated>;
    gestures.forEach((name) => {
      if (name === "setTool") {
        return;
      }
      delegates[name] = (argument?: any) => {
        const call = this.editor?.[name] as
          ((argument: unknown) => boolean) | undefined;
        if (call === undefined) {
          this.callbacks.refuse("unsupportedEdit", null);
          return false;
        }
        return call(argument);
      };
    });
    return delegates;
  }

  private operations() {
    return this.editor?.operations() ?? [];
  }

  /// Tells the host that the log moved.
  readonly changed = () => {
    const count = this.operations().length;
    this.callbacks.fire("onEditChange", {
      dirty: count > 0,
      operations: count,
      canUndo: this.editor?.canUndo?.() ?? false,
      canRedo: this.editor?.canRedo?.() ?? false,
    });
  };

  /// The undo chord. A form field keeps its own text undo, and a key the editor
  /// did not take is left to the browser.
  private readonly chordKey = (event: KeyboardEvent) => {
    if (
      !this.mode.editing ||
      event.altKey ||
      !(event.ctrlKey || event.metaKey)
    ) {
      return;
    }
    if (isFormField(event.target)) {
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
      sentLog: (invert, apply, rewritten) =>
        sentLog(invert, apply, this.presence.movePeers, rewritten),
      inverseOf,
      insertedText,
      automaticColor: this.colors.automaticColor,
      textDifference,
      characterOffset,
      revealCaret: () => {
        revealCaret(this.context);
      },
      gestures,
      supportsIn: this.supportsIn,
      attach: (editor) => {
        if (this.editor !== null) {
          throw new Error("the document has an editor already");
        }
        this.editor = editor;
        if (this.mode.editing) {
          editor.enable?.();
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
      changed: this.changed,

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
      ...this.delegates(),

      enable: this.mode.enable,
      disable: this.mode.disable,
      isEnabled: () => this.mode.editing,
      isEditable: () => this.mode.editable,
      hasCaret: () => this.mode.editing && (this.editor?.hasCaret?.() ?? false),
      setFramePrompt: (text) => {
        this.context.setStyle(
          this.body,
          "--odr-frame-prompt",
          JSON.stringify(String(text)),
        );
      },
      /// As `<body>` states it. Read per edit, so a host can widen it without a
      /// render.
      scope: () =>
        this.body.getAttribute("data-odr-editing-scope") === "paragraph"
          ? "paragraph"
          : "document",
      supports: (gesture) => this.supportsIn(gesture, this.api.editing.scope()),
      formats: () =>
        this.mode.editable ? (this.editor?.formats?.() ?? []) : [],
      documentColors: this.colors.documentColors,

      slideLayouts: () =>
        Array.from(
          this.context.findAll("template.odr-slide-template"),
          (template) => template.getAttribute("data-odr-name")!,
        ),
      usualSlideLayout: () => {
        const at = this.context
          .findAll("template.odr-slide-template")
          .findIndex((template) => template.hasAttribute("data-odr-usual"));
        return at < 0 ? null : at;
      },
      currentSlide: () => this.editor?.currentSlide?.() ?? null,
      sheetNames: () =>
        this.context.find("template.odr-sheet-template") === null
          ? []
          : Array.from(this.context.findAll(".odr-sheet"), (sheet) =>
              sheet.getAttribute("data-odr-sheet-name")!,
            ),

      setTool: (next) => this.pen.setTool(next === undefined ? null : next),
      getTool: this.pen.getTool,
      setPen: this.pen.setPen,

      /// The version is what the library takes; a check page asserts it, because
      /// nothing else here would notice the two drifting apart.
      getOperations: () =>
        JSON.stringify({
          version: 3,
          ops: this.operations().concat(this.editor?.pending?.() ?? []),
        }),
      undo: () => this.editor?.undo?.() ?? false,
      redo: () => this.editor?.redo?.() ?? false,
      committed: () => {
        this.editor?.committed?.();
        this.changed();
      },
      takeOperations: () => {
        // an open composition would be recorded between the two
        this.editor?.settle?.();
        const operations = this.api.editing.getOperations();
        this.api.editing.committed();
        return operations;
      },

      connect: this.streaming.connect,
      disconnect: this.streaming.disconnect,
      isConnected: () => this.outbox.session !== null,
      receive: this.streaming.receive,
      revision: () => this.outbox.session?.revision ?? null,
      peers: this.presence.listPeers,
      follow: this.presence.follow,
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
