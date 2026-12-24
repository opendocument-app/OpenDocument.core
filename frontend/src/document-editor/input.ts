// What the reader types, deletes and pastes, turned into steps.

import { gapOf, holdsContent, isCollapsed, samePlace } from "./caret.ts";
import type { Place, Span } from "./caret.ts";
import { extending } from "./deleting.ts";
import { followsField, precedesField } from "./edits.ts";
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

  private readonly onBeforeInput = (event: InputEvent) => {
    if (!event.cancelable || event.inputType.includes("Composition")) {
      this.beforeInput(event);
      return;
    }
    this.owner.model.withView(() => {
      this.beforeInput(event);
    });
    if (event.defaultPrevented) {
      this.revealCaret();
    }
  };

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

  private beforeInput(event: InputEvent) {
    // what the browser wrote before this is a gesture of its own
    this.owner.composition.recordWritten();
    this.owner.state.gesture += 1;
    const type = event.inputType;
    const at = this.owner.caret.rangeOf(event);

    if (!this.api.editing.isEnabled()) {
      this.owner.model.refuse(event, "readOnly", at);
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

    // a selected object goes with a delete and takes no text; alone in its
    // paragraph it has no run to name it by
    const alone =
      at === null ||
      (at.lineBreak === undefined &&
        at.boundary !== true &&
        at.start.run === null &&
        samePlace(at.start, at.end));
    const whole = alone ? this.owner.caret.selectedWhole() : null;
    if (at === null || whole !== null) {
      if (whole !== null) {
        event.preventDefault();
        if (type.startsWith("delete")) {
          this.owner.gestures.removeWhole(whole);
        }
        return;
      }
      this.owner.model.refuse(event, "range", at);
      return;
    }

    if (type === "insertParagraph") {
      if (this.api.editing.scope() === "paragraph") {
        this.owner.model.refuse(event, "outOfScope", at);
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
        this.owner.edits.restore({ paragraph, run: null, offset: 0 });
        return;
      }
      const split = this.owner.edits.splitAt(at);
      if (split === null) {
        this.owner.model.refuse(event, "range", at);
        return;
      }
      event.preventDefault();
      this.owner.edits.restore(split);
      return;
    }

    if (type === "insertLineBreak") {
      if (this.owner.model.outOfScope(at)) {
        this.owner.model.refuse(event, "outOfScope", at);
        return;
      }
      const broken = this.owner.edits.breakLineAt(at);
      if (broken === null) {
        this.owner.model.refuse(event, "range", at);
        return;
      }
      event.preventDefault();
      this.owner.edits.restore(broken);
      return;
    }

    if (type === "insertFromPaste") {
      const pasted = event.dataTransfer
        ? event.dataTransfer.getData("text/plain")
        : null;
      if (pasted === null) {
        this.owner.model.refuse(event, "unsupportedEdit", at);
        return;
      }
      // several lines open paragraphs
      if (
        this.owner.model.outOfScope(at) ||
        (this.api.editing.scope() === "paragraph" && /[\r\n]/.test(pasted))
      ) {
        this.owner.model.refuse(event, "outOfScope", at);
        return;
      }
      if (!this.paste(at, pasted)) {
        this.owner.model.refuse(event, "range", at);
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
        this.owner.model.refuse(event, "outOfScope", at);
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
        this.owner.model.refuse(event, "outOfScope", at);
        return;
      }
      this.owner.format.format({ align: alignment }, at);
      return;
    }

    const text = this.replacing[type];
    if (text === undefined) {
      this.owner.model.refuse(event, "unsupportedEdit", at);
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
      this.owner.edits.restore(at.start);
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
    if (this.owner.model.outOfScope(covering)) {
      this.owner.model.refuse(event, "outOfScope", at);
      return;
    }

    const caret = this.typeOver(covering, text(event), at);
    if (caret === null) {
      this.owner.model.refuse(event, "range", at);
      return;
    }
    event.preventDefault();
    this.owner.edits.restore(
      (type === "insertText" && this.owner.listGestures.listShortcut(caret)) ||
        caret,
    );
  }

  /// Writes @p typed over @p covering, in the style marked at @p at for the
  /// next character; the caret after it, null where the range refuses it.
  typeOver(covering: Span, typed: string, at: Span): Place | null {
    const caret = this.owner.edits.replaceRange(covering, typed);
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

  /// A paste is its lines: the first replaces the selection, each one after
  /// it opens a paragraph.
  private paste(at: Span, pasted: string) {
    const lines = pasted.split(/\r\n|\r|\n/);
    // refused before anything changes
    if (
      lines.length > 1 &&
      ((lines[0] === "" && followsField(at.start)) ||
        // the first split puts the field at the head of the next line
        (lines.slice(1, -1).includes("") && precedesField(at.end)))
    ) {
      return false;
    }
    let caret = this.owner.edits.replaceRange(at, lines[0]);
    if (caret === null) {
      return false;
    }
    for (let i = 1; i < lines.length; ++i) {
      caret = this.owner.edits.splitAt({ start: caret, end: caret });
      if (caret !== null && lines[i] !== "") {
        caret = this.owner.edits.replaceRange(
          { start: caret, end: caret },
          lines[i],
        );
      }
      if (caret === null) {
        // the lines before this one stand; a host replays onto a fresh decode
        return false;
      }
    }
    this.owner.edits.restore(caret);
    return true;
  }

  listenToInput() {
    if (this.parts.documentView) {
      this.parts.documentView.finishComposition =
        this.owner.composition.finishComposition;
    }
    this.context.listen(
      this.owner.model.root,
      "compositionstart",
      this.owner.composition.onCompositionStart,
    );
    this.context.listen(
      this.owner.model.root,
      "input",
      this.owner.composition.onInput,
    );
    this.context.listen(
      this.owner.model.root,
      "compositionend",
      this.owner.composition.onCompositionEnd,
    );
    this.context.listen(
      this.owner.model.root,
      "beforeinput",
      this.onBeforeInput,
    );
  }
}
