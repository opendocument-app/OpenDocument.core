// What the reader types, deletes and pastes, turned into steps.

import { elementOf } from "../dom.ts";
import type { EditRefusedReason, ListType } from "../../page-api";
import {
  besideRuns,
  caretSpan,
  gapOf,
  holdsContent,
  isCollapsed,
  startOf,
} from "./caret.ts";
import { extending } from "./deleting.ts";
import { aligning, toggling } from "./format.ts";
import { isBare, listOf } from "./lists.ts";
import { runsOf } from "./model.ts";
import type { Place, Span } from "./model.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

// a marker that a space typed after it, at a paragraph's start, makes a list
const listMarkers: Record<string, ListType> = {
  "-": "unordered",
  "*": "unordered",
  "1.": "ordered",
  "1)": "ordered",
};

function empty() {
  return "";
}

/// How far @p from to @p to lies outside @p start to @p end, signed.
function past(from: number, to: number, start: number, end: number) {
  return from < start ? from - start : Math.max(0, to - end);
}

export class Input extends Part<DocumentEditor> {
  private get edits() {
    return this.owner.edits;
  }

  private get model() {
    return this.owner.model;
  }

  // Every edit is one of two shapes: a range replaced by some text, or a
  // paragraph split where the caret sits. `text` reads what to put in.
  private readonly replacing: Record<string, (event: InputEvent) => string> = {
    insertText: this.parts.editing.insertedText,
    insertReplacementText: this.parts.editing.insertedText,
    deleteContent: empty,
    deleteContentBackward: empty,
    deleteContentForward: empty,
    deleteByCut: empty,
    deleteWordBackward: empty,
    deleteWordForward: empty,
    deleteSoftLineBackward: empty,
    deleteSoftLineForward: empty,
    deleteHardLineBackward: empty,
    deleteHardLineForward: empty,
    deleteEntireSoftLine: empty,
  };

  // whether the key pressed last pastes text alone
  private plainPaste = false;

  private readonly onKey = (event: KeyboardEvent) => {
    this.plainPaste =
      event.shiftKey &&
      (event.ctrlKey || event.metaKey) &&
      event.key.toLowerCase() === "v";
    // in a text with nothing in it, WebKit takes all markup away unasked
    if (event.key === "Backspace" && event.target === this.model.root) {
      this.owner.revertedEdit.watch(
        "deleteContentBackward",
        this.owner.caret.spanOf({}),
      );
    }
  };

  private readonly onBeforeInput = (event: InputEvent) => {
    this.owner.revertedEdit.stop();
    if (
      this.api.editing.isEnabled() &&
      this.owner.revertedEdit.reshapes(event)
    ) {
      this.owner.composition.recordWritten();
      this.owner.revertedEdit.watch(
        event.inputType,
        this.owner.caret.spanOf(event),
      );
      return;
    }
    if (!event.cancelable || event.inputType.includes("Composition")) {
      this.beforeInput(event);
      return;
    }
    this.edit(event);
  };

  private readonly onInput = (event: Event) => {
    const edit = this.owner.revertedEdit.takeBack();
    if (edit === null) {
      this.owner.composition.onInput(event);
      return;
    }
    this.edit(
      new InputEvent("beforeinput", { inputType: edit.type, cancelable: true }),
      edit.at,
    );
  };

  /// Does what @p event, which can be cancelled, asks for.
  private edit(event: InputEvent, at?: Span | null) {
    this.owner.history.withView(() => {
      this.beforeInput(event, at);
    });
    if (event.defaultPrevented) {
      this.revealCaret();
    }
  }

  /// Scrolls as far as the caret needs: the browser does so only for text it
  /// writes itself. A selection may end far from what the reader looks at.
  private revealCaret() {
    const selection = window.getSelection()!;
    if (!selection.isCollapsed || selection.rangeCount === 0) {
      return;
    }
    const caret = document.createRange();
    caret.setStart(selection.focusNode!, selection.focusOffset);
    const node = caret.startContainer;
    // an empty line has no rect of its own
    const measured =
      caret.getClientRects().length > 0 ? caret : elementOf(node)!;
    const rect = this.api.getViewportRect
      ? this.api.getViewportRect(measured)!
      : measured.getBoundingClientRect();
    const port = this.context.port;
    const shown = port.shown;
    const x = past(rect.left, rect.right, shown.left, shown.right);
    const y = past(rect.top, rect.bottom, shown.top, shown.bottom);
    if (x !== 0 || y !== 0) {
      (port.scroller ?? window).scrollBy({
        left: x,
        top: y,
        behavior: "instant",
      });
    }
  }

  /// @p stated is the range where @p event does not state it.
  private beforeInput(event: InputEvent, stated?: Span | null) {
    // what the browser wrote before this is a gesture of its own
    this.owner.composition.recordWritten();
    this.owner.history.beginGesture();
    const type = event.inputType;
    const at = stated === undefined ? this.owner.caret.spanOf(event) : stated;

    if (!this.api.editing.isEnabled()) {
      event.preventDefault();
      this.model.refuse("readOnly", at);
      return;
    }

    if (type === "historyUndo" || type === "historyRedo") {
      event.preventDefault();
      if (type === "historyUndo") {
        this.api.editing.undo();
      } else {
        this.api.editing.redo();
      }
      return;
    }

    // the browser writes these itself, and the `input` after it is recorded;
    // WebKit may let a composition be cancelled, but it is not an edit we own
    if (!event.cancelable || type.includes("Composition")) {
      this.owner.composition.beforeComposed(event, at);
      return;
    }
    this.owner.composition.release();

    event.preventDefault();
    const refused = this.answer(event, at);
    if (refused !== null) {
      this.model.refuse(refused, at);
    }
  }

  /// Does what the cancelled @p event asks for at @p at. Answers why it
  /// refuses, null where it does not.
  private answer(event: InputEvent, at: Span | null): EditRefusedReason | null {
    const type = event.inputType;
    // a selected object goes with a delete and takes no text
    const whole = this.owner.caret.objectAt(at);
    if (whole !== null) {
      if (type.startsWith("delete")) {
        this.owner.objectGestures.removeWhole(whole);
      }
      return null;
    }
    if (at === null) {
      return this.answerBesideRuns(event);
    }
    if (type === "insertParagraph") {
      return this.insertParagraph(at);
    }
    if (type === "insertLineBreak") {
      return this.model.outOfScope(at)
        ? "outOfScope"
        : this.land(this.edits.breakLineAt(at));
    }
    if (type === "insertFromPaste") {
      return this.paste(event.dataTransfer, at);
    }

    const property = toggling[type];
    const align = aligning[type];
    if (property !== undefined || align !== undefined) {
      // a chord is the shortcuts class, and a host may keep it
      if (!this.context.takesKeys("shortcuts")) {
        return null;
      }
      // The host draws no button for a key, so it cannot offer less here.
      // The chord keeps the gate `format` no longer carries.
      if (this.api.editing.scope() === "paragraph") {
        return "outOfScope";
      }
      if (property !== undefined) {
        this.owner.format.toggle(property, at);
      } else {
        this.owner.format.format({ align }, at);
      }
      return null;
    }

    const text = this.replacing[type];
    return text === undefined
      ? "unsupportedEdit"
      : this.replace(type, text(event), at);
  }

  /// `answer` where no run takes the caret.
  private answerBesideRuns(event: InputEvent): EditRefusedReason | null {
    const type = event.inputType;
    const at = this.owner.composition.selected();
    if (at === null) {
      return "range";
    }
    if (type === "insertText") {
      const place = this.owner.composition.runAtCaret()!;
      return this.replace(type, this.replacing[type](event), caretSpan(place));
    }
    if (type === "insertParagraph") {
      const place = at.start;
      const split = this.owner.history.perform(
        this.owner.paragraphs.splitParagraph(
          place.paragraph,
          place.after ?? null,
        ),
      );
      return this.land({
        run: null,
        offset: 0,
        paragraph: split.tail!,
        after: null,
      });
    }
    return toggling[type] === undefined && aligning[type] === undefined
      ? "range"
      : this.answer(event, at);
  }

  /// Puts the caret where an edit left it, null where the range refused it.
  private land(caret: Place | null): EditRefusedReason | null {
    if (caret === null) {
      return "range";
    }
    this.edits.restore(caret);
    return null;
  }

  /// Enter.
  private insertParagraph(at: Span) {
    if (this.api.editing.scope() === "paragraph") {
      return "outOfScope";
    }
    const paragraph = at.start.paragraph;
    if (!isCollapsed(at) || !isBare(paragraph)) {
      return this.land(this.edits.splitAt(at));
    }
    // in an empty item it ends the list there, as Word does; a nested one goes
    // a level higher first
    if (listOf(paragraph)!.level > 0) {
      this.owner.listGestures.shiftLevels([paragraph], -1, at);
      return null;
    }
    this.owner.history.perform(
      this.owner.listChanges.setParagraphList(paragraph, null),
    );
    return this.land(besideRuns(paragraph));
  }

  private paste(data: DataTransfer | null, at: Span) {
    const plain = this.plainPaste;
    this.plainPaste = false;
    return data === null
      ? "unsupportedEdit"
      : this.owner.pasting.paste(at, {
          text: data.getData("text/plain"),
          html: plain ? "" : data.getData("text/html"),
        });
  }

  /// Typing and every delete: @p typed goes over what @p at, or the key of
  /// @p type there, covers.
  private replace(type: string, typed: string, at: Span) {
    // Backspace at the start of an item takes its marker away first
    const opening = at.start.paragraph;
    if (
      type === "deleteContentBackward" &&
      isCollapsed(at) &&
      listOf(opening) !== null &&
      (at.start.run === null ||
        (at.start.offset === 0 &&
          runsOf(opening)[0] === at.start.run &&
          !holdsContent(gapOf(opening, null, at.start.run))))
    ) {
      this.owner.history.perform(
        this.owner.listChanges.setParagraphList(opening, null),
      );
      return this.land(at.start);
    }

    const covering =
      extending[type] === undefined
        ? at
        : this.owner.deleting.extendForDelete(at, extending[type]);
    if (covering === null) {
      // nothing to take: the key does nothing rather than being refused
      return null;
    }
    // a delete at a paragraph's start reaches into the one before it
    if (this.model.outOfScope(covering)) {
      return "outOfScope";
    }
    const caret = this.typeOver(covering, typed, at);
    const listed =
      caret !== null && type === "insertText" ? this.listShortcut(caret) : null;
    return this.land(listed ?? caret);
  }

  /// Writes @p typed over @p covering, in the style marked at @p at for the
  /// next character; the caret after it, null where the range refuses it.
  typeOver(covering: Span, typed: string, at: Span): Place | null {
    const caret = this.edits.replaceRange(covering, typed);
    if (
      caret === null ||
      typed === "" ||
      !this.owner.marks.pendingApplies(at)
    ) {
      return caret;
    }
    // the gate may have narrowed since the mark was set
    if (this.api.editing.scope() === "paragraph") {
      this.owner.marks.dropPending();
      return caret;
    }
    return this.owner.marks.applyPending(caret, typed);
  }

  /// Makes the paragraph a list item where @p caret follows a marker and the
  /// space just typed after it, as markdown and Word do, and answers the
  /// caret then; null where it does not. Undo brings the marker back.
  private listShortcut(caret: Place): Place | null {
    const paragraph = caret.paragraph;
    if (
      caret.run === null ||
      listOf(paragraph) !== null ||
      runsOf(paragraph)[0] !== caret.run ||
      !this.context.takesKeys("shortcuts") ||
      !this.model.offers("data-odr-formats", "list") ||
      this.api.editing.scope() === "paragraph"
    ) {
      return null;
    }
    const typed = caret.run.textContent.slice(0, caret.offset);
    const type = listMarkers[typed.slice(0, -1)];
    const at = caretSpan(caret);
    const first = this.owner.history.done.length;
    if (
      !typed.endsWith(" ") ||
      type === undefined ||
      this.owner.listGestures.listTargets([paragraph], { list: type }, at) ===
        null ||
      !this.owner.format.format({ list: type }, at)
    ) {
      return null;
    }
    // in the gesture `format` opened, so one undo takes both back
    this.owner.history.done[first].selectionBefore = {
      anchor: caret,
      focus: caret,
    };
    return this.edits.replaceRange(
      { start: startOf(caret.run), end: caret },
      "",
    );
  }

  listenToInput() {
    if (this.parts.documentView) {
      this.parts.documentView.finishComposition =
        this.owner.composition.finishComposition;
    }
    this.context.listen(
      this.model.root,
      "compositionstart",
      this.owner.composition.onCompositionStart,
    );
    this.context.listen(this.model.root, "input", this.onInput);
    this.context.listen(
      this.model.root,
      "compositionend",
      this.owner.composition.onCompositionEnd,
    );
    this.context.listen(this.model.root, "beforeinput", this.onBeforeInput);
    this.context.listenToKeys(this.onKey);
  }
}
