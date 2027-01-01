// What the reader types, deletes and pastes, turned into steps.

import { gapOf, holdsContent, isCollapsed } from "./caret.ts";
import type { Place, Span } from "./caret.ts";
import { extending } from "./deleting.ts";
import { aligning, toggling } from "./format.ts";
import { isBare, listOf } from "./lists.ts";
import { runsOf } from "./model.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

function empty() {
  return "";
}

/// How far @p from to @p to lies outside @p start to @p end, signed.
function past(from: number, to: number, start: number, end: number) {
  return from < start ? from - start : Math.max(0, to - end);
}

export class Input extends Part<TextEditor> {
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
  };

  private readonly onBeforeInput = (event: InputEvent) => {
    if (
      this.api.editing.isEnabled() &&
      this.owner.browserEdit.reshapes(event)
    ) {
      this.owner.composition.recordWritten();
      this.owner.browserEdit.watch(
        event.inputType,
        this.owner.caret.rangeOf(event),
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
    const edit = this.owner.browserEdit.takeBack();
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
    this.model.withView(() => {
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
      caret.getClientRects().length > 0
        ? caret
        : node.nodeType === 1
          ? (node as Element)
          : node.parentElement!;
    const rect = this.api.getViewportRect
      ? this.api.getViewportRect(measured)!
      : measured.getBoundingClientRect();
    // an on-screen keyboard shrinks only the visual viewport
    const shown = window.visualViewport;
    let top = shown ? shown.offsetTop : 0;
    let left = shown ? shown.offsetLeft : 0;
    let bottom = top + (shown ? shown.height : window.innerHeight);
    let right = left + (shown ? shown.width : window.innerWidth);
    const port = this.context.port;
    if (port.scroller !== null) {
      top = Math.max(top, port.top);
      left = Math.max(left, port.left);
      bottom = Math.min(bottom, port.bottom);
      right = Math.min(right, port.right);
    }
    const x = past(rect.left, rect.right, left, right);
    const y = past(rect.top, rect.bottom, top, bottom);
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
    this.owner.state.gesture += 1;
    const type = event.inputType;
    const at = stated === undefined ? this.owner.caret.rangeOf(event) : stated;

    if (!this.api.editing.isEnabled()) {
      this.model.refuse(event, "readOnly", at);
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

    // a selected object goes with a delete and takes no text
    const whole = this.owner.caret.objectAt(at);
    if (at === null || whole !== null) {
      if (whole !== null) {
        event.preventDefault();
        if (type.startsWith("delete")) {
          this.owner.gestures.removeWhole(whole);
        }
        return;
      }
      this.model.refuse(event, "range", at);
      return;
    }

    if (type === "insertParagraph") {
      if (this.api.editing.scope() === "paragraph") {
        this.model.refuse(event, "outOfScope", at);
        return;
      }
      // Enter in an empty item ends the list there, as Word does
      if (isCollapsed(at) && isBare(at.start.paragraph)) {
        event.preventDefault();
        const paragraph = at.start.paragraph;
        // a nested one goes a level higher first
        if (listOf(paragraph)!.level > 0) {
          this.owner.listGestures.shiftLevels([paragraph], -1, at);
          return;
        }
        this.owner.history.perform(
          this.owner.listChanges.setParagraphList(paragraph, null),
        );
        this.edits.restore({ paragraph, run: null, offset: 0 });
        return;
      }
      const split = this.edits.splitAt(at);
      if (split === null) {
        this.model.refuse(event, "range", at);
        return;
      }
      event.preventDefault();
      this.edits.restore(split);
      return;
    }

    if (type === "insertLineBreak") {
      if (this.model.outOfScope(at)) {
        this.model.refuse(event, "outOfScope", at);
        return;
      }
      const broken = this.edits.breakLineAt(at);
      if (broken === null) {
        this.model.refuse(event, "range", at);
        return;
      }
      event.preventDefault();
      this.edits.restore(broken);
      return;
    }

    if (type === "insertFromPaste") {
      const data = event.dataTransfer;
      const plain = this.plainPaste;
      this.plainPaste = false;
      const refused =
        data === null
          ? "unsupportedEdit"
          : this.owner.pasting.paste(at, {
              text: data.getData("text/plain"),
              html: plain ? "" : data.getData("text/html"),
            });
      if (refused !== null) {
        this.model.refuse(event, refused, at);
        return;
      }
      event.preventDefault();
      return;
    }

    const property = toggling[type];
    if (property !== undefined) {
      // the browser's own mark is never taken
      event.preventDefault();
      // a chord is the shortcuts class, and a host may keep it
      if (!this.context.takesKeys("shortcuts")) {
        return;
      }
      // The host draws no button for a key, so it cannot offer less here.
      // The chord keeps the gate `format` no longer carries.
      if (this.api.editing.scope() === "paragraph") {
        this.model.refuse(event, "outOfScope", at);
        return;
      }
      this.owner.format.toggle(property, at);
      return;
    }

    const alignment = aligning[type];
    if (alignment !== undefined) {
      event.preventDefault();
      if (!this.context.takesKeys("shortcuts")) {
        return;
      }
      if (this.api.editing.scope() === "paragraph") {
        this.model.refuse(event, "outOfScope", at);
        return;
      }
      this.owner.format.format({ align: alignment }, at);
      return;
    }

    const text = this.replacing[type];
    if (text === undefined) {
      this.model.refuse(event, "unsupportedEdit", at);
      return;
    }

    // Backspace at the start of an item takes its marker away first
    const opening = at.start.paragraph;
    if (
      type === "deleteContentBackward" &&
      isCollapsed(at) &&
      opening !== null &&
      listOf(opening) !== null &&
      (at.start.run === null ||
        (at.start.offset === 0 &&
          runsOf(opening)[0] === at.start.run &&
          !holdsContent(gapOf(opening, null, at.start.run))))
    ) {
      event.preventDefault();
      this.owner.history.perform(
        this.owner.listChanges.setParagraphList(opening, null),
      );
      this.edits.restore(at.start);
      return;
    }

    const covering =
      extending[type] === undefined
        ? at
        : this.owner.deleting.extendForDelete(at, extending[type]);
    if (covering === null) {
      // nothing to take: the key does nothing rather than being refused
      event.preventDefault();
      return;
    }
    // a delete at a paragraph's start reaches into the one before it
    if (this.model.outOfScope(covering)) {
      this.model.refuse(event, "outOfScope", at);
      return;
    }

    const caret = this.typeOver(covering, text(event), at);
    if (caret === null) {
      this.model.refuse(event, "range", at);
      return;
    }
    event.preventDefault();
    this.edits.restore(
      (type === "insertText" && this.owner.listGestures.listShortcut(caret)) ||
        caret,
    );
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
