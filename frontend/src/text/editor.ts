// The editing of a plain text: what is typed and composed, undo, and the edits
// of the other participants.

import { odr } from "../odr.ts";
import type { Op, SentLog, ShownSelection } from "../odr.ts";
import type { EditSelection, FileTextSelection } from "../../page-api";
import { Lines } from "./lines.ts";
import { invertChange, invertOp, offsetBefore, shiftedBy } from "./ops.ts";
import type { Change, LinePosition } from "./ops.ts";

type Direction = "backward" | "forward";

export class TextEditor {
  declare textBody: HTMLElement;
  declare lines: Lines;
  declare past: Change[];
  declare future: Change[];
  declare unrecorded: string | null;
  declare composing: boolean;
  declare sent: SentLog;

  constructor(textBody: HTMLElement) {
    this.textBody = textBody;
    this.lines = new Lines(textBody);
    this.past = [];
    this.future = [];
    // the text before what the browser is writing itself, null while it is not
    this.unrecorded = null;
    this.composing = false;
    const self = this;
    this.sent = odr.editing.sentLog(invertOp, (ops) => self.applyOps(ops));

    this.textBody.addEventListener("compositionstart", () => {
      if (!odr.editing.isEnabled()) {
        return;
      }
      self.recordWritten();
      if (!window.getSelection()!.isCollapsed) {
        self.removeTextAction("backward");
      }
      self.composing = true;
      self.watch();
    });

    this.textBody.addEventListener("compositionend", () => {
      self.composing = false;
      self.recordWritten();
    });

    this.textBody.addEventListener("input", () => {
      if (self.composing) {
        odr.editing.changed();
      } else {
        self.recordWritten();
      }
    });

    this.textBody.addEventListener("beforeinput", (event) => {
      if (
        odr.editing.isEnabled() &&
        (!event.cancelable ||
          event.isComposing ||
          /Composition/.test(event.inputType))
      ) {
        self.watch();
        return;
      }
      event.preventDefault();

      if (!odr.editing.isEnabled()) {
        odr.editing.refuse("readOnly", null);
        return;
      }

      self.endComposition();
      if (event.inputType === "historyUndo") {
        self.undo();
      } else if (event.inputType === "historyRedo") {
        self.redo();
      } else if (event.inputType === "insertText") {
        self.insertTextAction(event.data!);
      } else if (event.inputType === "insertReplacementText") {
        // a picked suggestion, over the word it replaces
        const target = event.getTargetRanges()[0];
        if (target !== undefined) {
          const range = document.createRange();
          range.setStart(target.startContainer, target.startOffset);
          range.setEnd(target.endContainer, target.endOffset);
          window.getSelection()!.removeAllRanges();
          window.getSelection()!.addRange(range);
        }
        self.insertTextAction(odr.editing.insertedText(event));
      } else if (event.inputType === "insertParagraph") {
        self.insertTextAction("\n");
      } else if (event.inputType === "deleteContentBackward") {
        self.removeTextAction("backward");
      } else if (event.inputType === "deleteContentForward") {
        self.removeTextAction("forward");
      } else {
        // a closed list, as the document editor's is: what we cannot record
        // is refused rather than swallowed
        odr.editing.refuse("unsupportedEdit", null);
      }
    });

    this.textBody.addEventListener("paste", (event) => {
      event.preventDefault();
      if (!odr.editing.isEnabled()) {
        odr.editing.refuse("readOnly", null);
        return;
      }
      self.endComposition();
      self.insertTextAction(
        event.clipboardData!.getData("text/plain").replace(/\r\n?/g, "\n"),
      );
    });

    this.textBody.addEventListener("drop", (event) => {
      event.preventDefault();
    });

    this.textBody.addEventListener("dragover", (event) => {
      event.preventDefault();
    });
  }

  placeCursorAt(position: LinePosition) {
    const point = this.lines.pointIn(
      this.lines.getLine(position.line)!,
      position.offset,
    );
    const range = document.createRange();
    range.setStart(point[0], point[1]);
    range.collapse(true);

    const selection = window.getSelection()!;
    selection.removeAllRanges();
    selection.addRange(range);
  }

  doChange(change: Change) {
    if (change.type === "insertText") {
      return this.lines.insertText(change.position, change.text);
    }
    this.lines.removeText(
      change.position,
      this.lines.movePosition(change.position, change.text.length),
    );
    return change.position;
  }

  /// Does @p change and puts the caret where it ends, if it is in the text.
  replay(change: Change) {
    const inText = this.caretOffset() !== null;
    const end = this.doChange(change);
    if (inText) {
      this.moveCaret(this.lines.offsetOf(end));
    }
  }

  /// Does @p change as another's edit is done: the caret stays by its text.
  takeBack(change: Change) {
    const caret = this.caretOffset();
    const op = this.opOf(change);
    this.doChange(change);
    this.moveCaret(shiftedBy(op, caret));
  }

  /// The caret as an offset into the whole text, null outside it.
  caretOffset() {
    const selection = window.getSelection()!;
    if (
      selection.rangeCount !== 1 ||
      !this.textBody.contains(selection.anchorNode)
    ) {
      return null;
    }
    const at = this.lines.getPosition(
      selection.anchorNode!,
      selection.anchorOffset,
    );
    return at.line === -1 ? null : this.lines.offsetOf(at);
  }

  /// Puts the caret at @p offset, null for nowhere. A selection in the text
  /// would focus it, so what had the focus gets it back.
  moveCaret(offset: number | null) {
    const position = offset === null ? null : this.lines.positionAt(offset);
    if (
      position === null ||
      this.lines.getLine(position.line)!.firstChild === null
    ) {
      return;
    }
    const focused = document.activeElement;
    this.placeCursorAt(position);
    if (focused === null || focused === document.body) {
      this.textBody.blur();
    } else if (focused !== document.activeElement) {
      (focused as HTMLElement).focus({ preventScroll: true });
    }
  }

  // ------------------------------------------------- what the browser writes

  /// Keeps the text as it is ahead of an input that cannot be cancelled.
  watch() {
    if (this.unrecorded === null) {
      this.unrecorded = this.lines.text();
    }
  }

  /// Records what the browser wrote since `watch`.
  recordWritten() {
    if (this.unrecorded === null) {
      return;
    }
    const before = this.unrecorded;
    this.unrecorded = null;
    // a browser may take the last line away with its last text
    if (this.lines.getLine(0) === null) {
      const chunk = document.createElement("div");
      chunk.className = "odr-text-lines";
      chunk.appendChild(document.createElement("div"));
      this.textBody.appendChild(chunk);
    }
    const written = odr.editing.textDifference(before, this.lines.text());
    if (written.deleted === "" && written.inserted === "") {
      return;
    }
    const position = this.lines.positionAt(written.offset)!;
    const line = this.lines.getLine(position.line)!;
    if (line.firstChild === null) {
      this.lines.setLineText(line, "");
      this.placeCursorAt(position);
    }
    this.lines.renumber();
    if (written.deleted !== "") {
      this.pushChange({
        type: "removeText",
        text: written.deleted,
        position,
      });
    }
    if (written.inserted !== "") {
      this.pushChange({
        type: "insertText",
        text: written.inserted,
        position,
      });
    }
  }

  /// Records a composition a scripted edit is about to cut short, which the
  /// browser ends without a `compositionend`.
  endComposition() {
    this.composing = false;
    this.recordWritten();
  }

  composed() {
    return this.unrecorded !== null && this.unrecorded !== this.lines.text();
  }

  pushChange(change: Change) {
    const self = this;
    this.past.push(change);
    this.future = [];
    this.send(change, () => {
      self.takeBack(invertChange(change));
      self.past.splice(self.past.lastIndexOf(change), 1);
    });
    odr.editing.changed();
  }

  undo() {
    this.endComposition();
    if (this.past.length === 0) {
      return false;
    }
    const self = this;
    const change = this.past.pop()!;
    this.future.push(change);
    this.replay(invertChange(change));
    this.send(invertChange(change), () => {
      self.takeBack(change);
      self.future.splice(self.future.lastIndexOf(change), 1);
      self.past.push(change);
    });
    odr.editing.changed();
    return true;
  }

  redo() {
    this.endComposition();
    if (this.future.length === 0) {
      return false;
    }
    const self = this;
    const change = this.future.pop()!;
    this.past.push(change);
    this.replay(change);
    this.send(change, () => {
      self.takeBack(invertChange(change));
      self.past.splice(self.past.lastIndexOf(change), 1);
      self.future.push(change);
    });
    odr.editing.changed();
    return true;
  }

  // ------------------------------------------------------------- streaming

  /// @p offset into the text as last recorded.
  recordedOffset(offset: number) {
    if (this.unrecorded === null) {
      return offset;
    }
    const written = odr.editing.textDifference(
      this.unrecorded,
      this.lines.text(),
    );
    return offsetBefore(offset, written);
  }

  /// The local selection as offsets into the whole text, null outside it.
  presence(): EditSelection | null {
    const selection = window.getSelection();
    if (
      selection === null ||
      selection.anchorNode === null ||
      !this.textBody.contains(selection.anchorNode) ||
      !this.textBody.contains(selection.focusNode)
    ) {
      return null;
    }
    const anchor = this.lines.getPosition(
      selection.anchorNode,
      selection.anchorOffset,
    );
    const focus = this.lines.getPosition(
      selection.focusNode!,
      selection.focusOffset,
    );
    if (anchor.line === -1 || focus.line === -1) {
      return null;
    }
    return {
      ranges: [
        {
          anchor: { offset: this.recordedOffset(this.lines.offsetOf(anchor)) },
          focus: { offset: this.recordedOffset(this.lines.offsetOf(focus)) },
        },
      ],
    };
  }

  /// Where @p selection shows now, for `odr.highlight`.
  shownSelection(selection: FileTextSelection): ShownSelection {
    const ranges: Range[] = [];
    let caret: Range | null = null;
    const self = this;
    selection.ranges.forEach((range) => {
      const from = Math.min(range.anchor.offset, range.focus.offset);
      const to = Math.max(range.anchor.offset, range.focus.offset);
      const start = self.lines.pointAt(from);
      const end = self.lines.pointAt(to);
      const focus = self.lines.pointAt(range.focus.offset);
      if (start === null || end === null) {
        return;
      }
      caret = document.createRange();
      caret.setStart(focus![0], focus![1]);
      if (from < to) {
        const tinted = document.createRange();
        tinted.setStart(start[0], start[1]);
        tinted.setEnd(end[0], end[1]);
        ranges.push(tinted);
      }
    });
    const last = selection.ranges[selection.ranges.length - 1];
    const at =
      last === undefined ? null : this.lines.positionAt(last.focus.offset);
    return {
      ranges,
      caret,
      target: at === null ? null : this.lines.getLine(at.line),
    };
  }

  /// The op @p change is on the wire.
  opOf(change: Change): Op {
    return {
      op: change.type === "insertText" ? "insertText" : "deleteText",
      offset: this.lines.offsetOf(change.position),
      text: change.text,
    };
  }

  /// Sends @p change while connected, with how to take it back.
  send(change: Change, takeBack: () => void) {
    const op = this.opOf(change);
    this.sent.remember(odr.editing.submit([op]), [op], takeBack);
  }

  /// Applies another participant's @p ops, whole or not at all, keeping the
  /// caret where its text went. The page's own undo history ends there.
  applyOps(ops: Op[]) {
    let caret = this.caretOffset();
    const applied: Change[] = [];
    for (let i = 0; i < ops.length; ++i) {
      const op = ops[i];
      const position = this.lines.positionAt(op.offset);
      const change: Change = {
        type: op.op === "insertText" ? "insertText" : "removeText",
        text: op.text,
        position: position!,
      };
      if (
        position === null ||
        (op.op !== "insertText" && op.op !== "deleteText") ||
        (op.op === "deleteText" &&
          this.lines.getText(
            position,
            this.lines.movePosition(position, op.text.length),
          ) !== op.text)
      ) {
        for (let j = applied.length - 1; j >= 0; --j) {
          this.doChange(invertChange(applied[j]));
        }
        return false;
      }
      this.doChange(change);
      applied.push(change);
      caret = shiftedBy(op, caret);
    }
    this.past = [];
    this.future = [];
    this.moveCaret(caret);
    odr.editing.changed();
    return true;
  }

  insertTextAction(text: string) {
    const selection = window.getSelection()!;
    if (selection.rangeCount !== 1) {
      odr.editing.refuse("range", null);
      return;
    }
    const range = selection.getRangeAt(0);
    const position = this.lines.getPosition(
      range.startContainer,
      range.startOffset,
    );

    if (
      range.startContainer !== range.endContainer ||
      range.startOffset !== range.endOffset
    ) {
      this.removeTextAction("backward");
    }

    const newPosition = this.lines.insertText(position, text);
    this.pushChange({ type: "insertText", text, position });
    this.placeCursorAt(newPosition);
  }

  adjacentCharacter(position: LinePosition, direction: number): LinePosition {
    const text = this.lines.getLineText(this.lines.getLine(position.line)!);
    const next = odr.editing.characterOffset(text, position.offset, direction);
    return next === position.offset
      ? this.lines.movePosition(position, direction)
      : { line: position.line, offset: next };
  }

  removeTextAction(mode: Direction) {
    const selection = window.getSelection()!;
    if (selection.rangeCount !== 1) {
      odr.editing.refuse("range", null);
      return;
    }
    const range = selection.getRangeAt(0);
    const startPosition = this.lines.getPosition(
      range.startContainer,
      range.startOffset,
    );
    const endPosition = this.lines.getPosition(
      range.endContainer,
      range.endOffset,
    );
    const isSelected =
      range.startContainer !== range.endContainer ||
      range.startOffset !== range.endOffset;

    const from = isSelected
      ? startPosition
      : mode === "forward"
        ? startPosition
        : this.adjacentCharacter(startPosition, -1);
    const to = isSelected
      ? endPosition
      : mode === "forward"
        ? this.adjacentCharacter(endPosition, 1)
        : endPosition;

    if (from.line === to.line && from.offset === to.offset) {
      return;
    }

    const removedText = this.lines.getText(from, to);
    this.lines.removeText(from, to);
    this.pushChange({
      type: "removeText",
      text: removedText,
      position: from,
    });
    this.placeCursorAt(from);
  }
}
