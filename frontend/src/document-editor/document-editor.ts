// What the editor offers `odr.editing`.

import type { ShownSelection } from "../odr.ts";
import type { EditGesture, EditSelection, FormatKey } from "../../page-api";
import { Installed } from "../lifecycle.ts";
import { RevertedEdit } from "./reverted-edit.ts";
import { Caret } from "./caret.ts";
import { Comments } from "./comments.ts";
import { Composition } from "./composition.ts";
import { Deleting } from "./deleting.ts";
import { Edits } from "./edits.ts";
import { Format, paragraphKeys } from "./format.ts";
import { EmptyFrames } from "./empty-frames.ts";
import { Frames } from "./frames.ts";
import { ObjectGestures } from "./object-gestures.ts";
import { History } from "./history.ts";
import { Input } from "./input.ts";
import { Keys } from "./keys.ts";
import { ListChanges } from "./list-changes.ts";
import { ListGestures } from "./list-gestures.ts";
import { Lists } from "./lists.ts";
import { Marks } from "./marks.ts";
import { Model } from "./model.ts";
import { Paragraphs } from "./paragraphs.ts";
import { Pasting } from "./pasting.ts";
import { Pictures } from "./pictures.ts";
import { Presence } from "./session/presence.ts";
import { Remote } from "./session/remote.ts";
import { Removed } from "./removed.ts";
import { Restore } from "./session/restore.ts";
import { Sending } from "./session/sending.ts";
import { Slides } from "./slides.ts";
import { RunSteps } from "./run-steps.ts";
import { PenStrokes } from "./strokes.ts";
import { StepSelections } from "./step-selection.ts";
import { properties, Styles } from "./styles.ts";
import { TableGestures } from "./table-gestures.ts";
import { Tables } from "./tables.ts";

export class DocumentEditor extends Installed {
  readonly revertedEdit = new RevertedEdit(this);
  readonly caret = new Caret(this);
  readonly comments = new Comments(this);
  readonly composition = new Composition(this);
  readonly deleting = new Deleting(this);
  readonly edits = new Edits(this);
  readonly emptyFrames = new EmptyFrames(this);
  readonly format = new Format(this);
  readonly frames = new Frames(this);
  readonly objectGestures = new ObjectGestures(this);
  readonly history = new History(this);
  readonly input = new Input(this);
  readonly keys = new Keys(this);
  readonly listChanges = new ListChanges(this);
  readonly listGestures = new ListGestures(this);
  readonly lists = new Lists(this);
  readonly marks = new Marks(this);
  readonly model = new Model(this);
  readonly paragraphs = new Paragraphs(this);
  readonly pasting = new Pasting(this);
  readonly pictures = new Pictures(this);
  readonly presence = new Presence(this);
  readonly remote = new Remote(this);
  readonly removed = new Removed(this);
  readonly restore = new Restore(this);
  readonly sending = new Sending(this, (ops) => this.remote.applyRemote(ops));
  readonly slides = new Slides(this);
  readonly runSteps = new RunSteps(this);
  readonly stepSelections = new StepSelections(this);
  readonly strokes = new PenStrokes(this);
  readonly styles = new Styles(this);
  readonly tableGestures = new TableGestures(this);
  readonly tables = new Tables(this);

  private readonly onSelectionChange = () => {
    this.format.reportSelection(false);
    this.frames.markActiveFrame();
    this.frames.markSelectedFrame();
  };

  private listen() {
    this.context.listen(document, "selectionchange", this.onSelectionChange);
    this.context.listen(
      this.model.root,
      "pointerdown",
      this.frames.onHandleDown,
    );
    if (window.visualViewport) {
      this.context.listen(
        window.visualViewport,
        "resize",
        this.frames.sizeHandles,
      );
    }
    this.context.listenToKeys(this.keys.onEscape);
    this.context.listen(this.model.root, "mousedown", this.frames.onFrameDown);
    this.context.listenToKeys(this.keys.onTab);
    this.context.listen(
      this.context.root,
      "odr-chunk-filled",
      this.emptyFrames.onChunkFilled,
    );
    this.input.listenToInput();
  }

  /// Runs @p change, which takes edits back and others again.
  private rewinding<T>(change: () => T) {
    this.marks.dropPending();
    const result = this.history.withView(change);
    this.emptyFrames.mark();
    return result;
  }

  start() {
    this.context.own(() => this.emptyFrames.unmark());
    this.context.own(() => this.composition.release());
    this.listen();
    this.lists.noteStyles();
    this.parts.editing.attach({
      enable: () => {
        this.model.root.setAttribute("contenteditable", "true");
        this.emptyFrames.mark();
        this.frames.markActiveFrame();
        this.frames.markSelectedFrame();
      },
      disable: () => {
        this.composition.finishComposition();
        this.marks.dropPending();
        this.model.root.removeAttribute("contenteditable");
        this.frames.markActiveFrame();
        this.frames.markSelectedFrame();
      },
      operations: this.history.operations,
      connect: (id: number) => {
        this.model.mintAs(id);
        this.sending.sent.clear();
        if (this.history.undone.length > 0) {
          this.history.undone.length = 0;
          // a host shows whether there is a redo
          this.parts.editing.changed();
        }
      },
      applyRemote: this.remote.applyRemote,
      presence: this.presence.presence,
      precedes: this.presence.precedes,
      resolveSelection: this.presence.shownSelection as (
        selection: EditSelection,
      ) => ShownSelection,
      /// Records what an open composition wrote, so it is a step of its own
      /// before the page takes an answer or another participant's edit.
      settle: () => {
        this.composition.finishComposition();
        this.composition.recordWritten();
      },
      disconnect: () => {
        this.sending.sent.clear();
      },
      acknowledged: this.sending.sent.acknowledged,
      awaitsComposition: this.composition.awaited,
      rebase: this.sending.sent.rebase,
      drop: (transaction) => this.sending.sent.drop(transaction),
      needsOrder: this.sending.needsOrder,
      reorder: () =>
        this.remote.remaking(() =>
          this.rewinding(() => this.sending.sent.reorder()),
        ),
      rollback: (first) =>
        this.rewinding(() => this.sending.sent.rollback(first)),
      formats: () =>
        (properties as FormatKey[])
          .concat(paragraphKeys)
          .filter((key) => this.model.offers("data-odr-formats", key)),
      shiftIndent: (out) => this.format.shiftIndent(out === true),
      strokes: this.strokes.calls,
      supports: (gesture, scope) => {
        // hosts tell a sheet by these
        if (/^(insert|delete)(Rows|Columns)$/.test(gesture)) {
          return false;
        }
        if (gesture === "shiftIndent") {
          return (
            this.model.offers("data-odr-formats", "indent") ||
            this.model.offers("data-odr-formats", "level")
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
        if (scope === "paragraph") {
          return false;
        }
        if (needs !== undefined) {
          return this.context.find(needs) !== null;
        }
        // of these, a slide takes a picture only
        return (
          inserts === null ||
          (this.model.offers("data-odr-inserts", inserts!) &&
            (inserts === "picture" || this.model.pages().length === 0))
        );
      },
      paste: (request) => this.pasting.pasteRequest(request ?? {}),
      insertSlide: (request) =>
        this.composition.apart(() => this.slides.insertSlide(request ?? {})),
      insertTextBox: (request) =>
        this.composition.apart(() => this.slides.insertTextBox(request ?? {})),
      removeSlide: (request) =>
        this.composition.apart(() => this.slides.removeSlide(request ?? {})),
      moveSlide: (request) =>
        this.composition.apart(() => this.slides.moveSlide(request ?? {})),
      currentSlide: this.slides.currentSlide,
      hasCaret: () => this.composition.insertSpan() !== null,
      removeTable: this.tableGestures.removeTable,
      insertTable: (request) =>
        this.composition.apart(() =>
          this.tableGestures.insertTable(request ?? {}),
        ),
      insertTableRow: (request) =>
        this.tableGestures.changeLines("row", "insert", request),
      removeTableRow: () => this.tableGestures.changeLines("row", "remove"),
      insertTableColumn: (request) =>
        this.tableGestures.changeLines("column", "insert", request),
      removeTableColumn: () =>
        this.tableGestures.changeLines("column", "remove"),
      insertImage: (request) =>
        this.composition.apart(() =>
          this.pictures.insertPicture(request || {}),
        ),
      // the names a sheet has for them
      insertRows: (where) =>
        this.tableGestures.changeLines("row", "insert", {
          after: where === "below",
        }),
      deleteRows: () => this.tableGestures.changeLines("row", "remove"),
      insertColumns: (where) =>
        this.tableGestures.changeLines("column", "insert", {
          after: where === "right",
        }),
      deleteColumns: () => this.tableGestures.changeLines("column", "remove"),
      insertComment: (request) =>
        this.composition.apart(() =>
          this.comments.insertComment(request ?? {}),
        ),
      format: (style) =>
        this.composition.apart(() =>
          this.format.format(style, this.composition.selected()),
        ),
      toggle: (property) =>
        this.composition.apart(() =>
          this.format.toggle(property, this.composition.selected()),
        ),
      canUndo: () => this.history.done.length > 0,
      canRedo: () => this.history.undone.length > 0,
      undo: () => this.composition.apart(() => this.history.undo()),
      redo: () => this.composition.apart(() => this.history.redo()),
      committed: () => {
        this.composition.finishComposition();
        this.marks.dropPending();
        this.history.done.length = 0;
        this.history.undone.length = 0;
      },
    });
  }
}
