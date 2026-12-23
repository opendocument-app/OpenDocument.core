// The plain-text editor, which attaches to `odr.editing` like every other
// format's. The lines sit in chunks, and the first line of each states the
// number it counts from. See `docs/design/txt-editing.md`.

import { odr } from "./odr.ts";
import type { Boundary, Op, SentLog, ShownSelection } from "./odr.ts";
import type { EditSelection, FileTextSelection } from "../page-api";

/// A place in the text by its line. `line` is -1 outside the text.
interface LinePosition {
  line: number;
  offset: number;
}

interface LineEdge {
  line: Element | null;
  end: boolean;
}

interface Change {
  type: "insertText" | "removeText";
  text: string;
  position: LinePosition;
}

type Direction = "backward" | "forward";

class TextEditor {
  declare textBody: HTMLElement;
  declare past: Change[];
  declare future: Change[];
  declare unrecorded: string | null;
  declare composing: boolean;
  declare sent: SentLog;

  constructor(textBody: HTMLElement) {
    this.textBody = textBody;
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

  isLine(node: Node) {
    return (
      node.parentNode !== null && node.parentNode.parentNode === this.textBody
    );
  }

  nextLine(line: Element): Element | null {
    if (line.nextElementSibling !== null) {
      return line.nextElementSibling;
    }
    let chunk = (line.parentNode as Element).nextElementSibling;
    while (chunk !== null && chunk.firstElementChild === null) {
      chunk = chunk.nextElementSibling;
    }
    return chunk !== null ? chunk.firstElementChild : null;
  }

  previousLine(line: Element): Element | null {
    if (line.previousElementSibling !== null) {
      return line.previousElementSibling;
    }
    let chunk = (line.parentNode as Element).previousElementSibling;
    while (chunk !== null && chunk.lastElementChild === null) {
      chunk = chunk.previousElementSibling;
    }
    return chunk !== null ? chunk.lastElementChild : null;
  }

  /// The line a point between lines or chunks leads, or the last one.
  lineFrom(container: Element, offset: number): LineEdge {
    let child: Node | null = container.childNodes[offset] || null;
    while (child !== null && child.nodeType !== 1) {
      child = child.nextSibling;
    }
    if (child !== null) {
      return {
        line:
          container === this.textBody
            ? (child as Element).firstElementChild
            : (child as Element),
        end: false,
      };
    }
    const chunk =
      container === this.textBody ? container.lastElementChild : container;
    return { line: chunk && chunk.lastElementChild, end: true };
  }

  // Ignore formatting whitespace nodes when indexing lines.
  // Measure offsets from the line ancestor, including nested search marks.
  getPosition(container: Node, offset: number): LinePosition {
    if (
      container === this.textBody ||
      (container.parentNode === this.textBody && container.nodeType === 1)
    ) {
      const at = this.lineFrom(container as Element, offset);
      if (at.line) {
        return this.getPosition(
          at.line,
          at.end ? at.line.childNodes.length : 0,
        );
      }
    }
    let line: Node | null = container;
    while (line !== null && !this.isLine(line)) {
      line = line.parentNode;
    }
    if (line === null) {
      return { line: -1, offset };
    }
    let lineNr = Array.prototype.indexOf.call(line.parentNode!.children, line);
    for (
      let chunk = (line.parentNode as Element).previousElementSibling;
      chunk !== null;
      chunk = chunk.previousElementSibling
    ) {
      lineNr += chunk.childElementCount;
    }
    const range = document.createRange();
    range.selectNodeContents(line);
    range.setEnd(container, offset);
    return { line: lineNr, offset: range.toString().length };
  }

  getLine(lineNr: number): Element | null {
    const chunks = this.textBody.children;
    for (let i = 0; i < chunks.length; ++i) {
      if (lineNr < chunks[i].childElementCount) {
        return chunks[i].children[lineNr];
      }
      lineNr -= chunks[i].childElementCount;
    }
    return null;
  }

  /// Where each chunk counts from, and the digits of the gutter, after an
  /// edit added or removed lines. A chunk with no line left goes, because it
  /// would keep its height.
  renumber() {
    let start = 0;
    for (let chunk = this.textBody.firstElementChild; chunk !== null;) {
      const next = chunk.nextElementSibling;
      if (chunk.childElementCount === 0) {
        this.textBody.removeChild(chunk);
      } else {
        (chunk.firstElementChild as HTMLElement).style.counterReset =
          `odr-line ${start}`;
        start += chunk.childElementCount;
      }
      chunk = next;
    }
    (this.textBody.parentNode as HTMLElement).style.setProperty(
      "--odr-text-digits",
      String(String(start).length),
    );
  }

  getLineText(line: Element) {
    return line.textContent!;
  }

  setLineText(line: Element, text: string) {
    line.textContent = text;
    if (text === "") {
      line.appendChild(document.createElement("br"));
    }
  }

  // Counts a line break as one character.
  movePosition(position: LinePosition, delta: number): LinePosition {
    let remainingDelta = Math.abs(delta);
    const sign = delta >= 0 ? 1 : -1;

    let lineNr = position.line;
    let offset = position.offset;
    let line: Element | null = this.getLine(lineNr)!;
    let lineLength = this.getLineText(line).length;

    while (true) {
      const remaining = sign > 0 ? lineLength - offset : offset;
      const step = Math.min(remaining, remainingDelta);
      offset += sign * step;
      remainingDelta -= step;
      if (remainingDelta === 0) {
        break;
      }

      line = sign > 0 ? this.nextLine(line) : this.previousLine(line);
      if (line === null) {
        break;
      }
      lineLength = this.getLineText(line).length;
      lineNr += sign;
      offset = sign > 0 ? 0 : lineLength;
      remainingDelta -= 1;
    }

    return { line: lineNr, offset };
  }

  getText(from: LinePosition, to: LinePosition) {
    let result = "";
    let line = this.getLine(from.line)!;
    for (let lineNr = from.line; lineNr <= to.line; ++lineNr) {
      if (lineNr > from.line) {
        result += "\n";
        line = this.nextLine(line)!;
      }
      const lineText = this.getLineText(line);
      if (from.line === to.line) {
        result += lineText.slice(from.offset, to.offset);
      } else if (lineNr === from.line) {
        result += lineText.slice(from.offset);
      } else if (lineNr === to.line) {
        result += lineText.slice(0, to.offset);
      } else {
        result += lineText;
      }
    }
    return result;
  }

  insertText(position: LinePosition, text: string): LinePosition {
    const textLines = text.split("\n");

    let line = this.getLine(position.line)!;
    const originalText = this.getLineText(line);

    if (textLines.length === 1) {
      this.setLineText(
        line,
        originalText.slice(0, position.offset) +
          textLines[0] +
          originalText.slice(position.offset),
      );
      return {
        line: position.line,
        offset: position.offset + textLines[0].length,
      };
    }

    for (let i = 0; i < textLines.length; ++i) {
      if (i > 0) {
        line.parentNode!.insertBefore(
          document.createElement("div"),
          line.nextElementSibling,
        );
        line = line.nextElementSibling!;
      }

      if (i === 0) {
        this.setLineText(
          line,
          originalText.slice(0, position.offset) + textLines[i],
        );
      } else if (i === textLines.length - 1) {
        this.setLineText(
          line,
          textLines[i] + originalText.slice(position.offset),
        );
      } else {
        this.setLineText(line, textLines[i]);
      }
    }

    this.renumber();
    return {
      line: position.line + textLines.length - 1,
      offset: textLines[textLines.length - 1].length,
    };
  }

  removeText(from: LinePosition, to: LinePosition) {
    const firstLine = this.getLine(from.line)!;
    const lastLine = this.getLine(to.line)!;

    this.setLineText(
      firstLine,
      this.getLineText(firstLine).slice(0, from.offset) +
        this.getLineText(lastLine).slice(to.offset),
    );

    for (let lineNr = from.line + 1; lineNr <= to.line; ++lineNr) {
      const removed = this.nextLine(firstLine)!;
      const chunk = removed.parentNode as Element;
      chunk.removeChild(removed);
      if (chunk.childElementCount === 0) {
        chunk.remove();
      }
    }
    this.renumber();
  }

  placeCursorAt(position: LinePosition) {
    const point = this.pointIn(this.getLine(position.line)!, position.offset);
    const range = document.createRange();
    range.setStart(point[0], point[1]);
    range.collapse(true);

    const selection = window.getSelection()!;
    selection.removeAllRanges();
    selection.addRange(range);
  }

  doChange(change: Change) {
    if (change.type === "insertText") {
      return this.insertText(change.position, change.text);
    }
    this.removeText(
      change.position,
      this.movePosition(change.position, change.text.length),
    );
    return change.position;
  }

  /// Does @p change and puts the caret where it ends, if it is in the text.
  replay(change: Change) {
    const inText = this.caretOffset() !== null;
    const end = this.doChange(change);
    if (inText) {
      this.moveCaret(this.offsetOf(end));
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
    const at = this.getPosition(selection.anchorNode!, selection.anchorOffset);
    return at.line === -1 ? null : this.offsetOf(at);
  }

  /// Puts the caret at @p offset, null for nowhere. A selection in the text
  /// would focus it, so what had the focus gets it back.
  moveCaret(offset: number | null) {
    const position = offset === null ? null : this.positionAt(offset);
    if (position === null || this.getLine(position.line)!.firstChild === null) {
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
      this.unrecorded = this.text();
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
    if (this.getLine(0) === null) {
      const chunk = document.createElement("div");
      chunk.className = "odr-text-lines";
      chunk.appendChild(document.createElement("div"));
      this.textBody.appendChild(chunk);
    }
    const written = odr.editing.textDifference(before, this.text());
    if (written.deleted === "" && written.inserted === "") {
      return;
    }
    const position = this.positionAt(written.offset)!;
    const line = this.getLine(position.line)!;
    if (line.firstChild === null) {
      this.setLineText(line, "");
      this.placeCursorAt(position);
    }
    this.renumber();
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
    return this.unrecorded !== null && this.unrecorded !== this.text();
  }

  invertChange(change: Change): Change {
    return {
      type: change.type === "insertText" ? "removeText" : "insertText",
      text: change.text,
      position: change.position,
    };
  }

  pushChange(change: Change) {
    const self = this;
    this.past.push(change);
    this.future = [];
    this.send(change, () => {
      self.takeBack(self.invertChange(change));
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
    this.replay(this.invertChange(change));
    this.send(this.invertChange(change), () => {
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
      self.takeBack(self.invertChange(change));
      self.past.splice(self.past.lastIndexOf(change), 1);
      self.future.push(change);
    });
    odr.editing.changed();
    return true;
  }

  // ------------------------------------------------------------- streaming

  /// Where @p position falls in the whole text, a line break counting one,
  /// in UTF-16 code units as the ops count.
  offsetOf(position: LinePosition) {
    let offset = position.offset;
    let line = this.getLine(0)!;
    for (let lineNr = 0; lineNr < position.line; ++lineNr) {
      offset += this.getLineText(line).length + 1;
      line = this.nextLine(line)!;
    }
    return offset;
  }

  /// The position @p offset of the whole text falls at; null past its end.
  positionAt(offset: number): LinePosition | null {
    let lineNr = 0;
    for (
      let line = this.getLine(0);
      line !== null;
      line = this.nextLine(line)
    ) {
      const length = this.getLineText(line).length;
      if (offset <= length) {
        return { line: lineNr, offset };
      }
      offset -= length + 1;
      ++lineNr;
    }
    return null;
  }

  /// The DOM point at @p offset into the whole text, null past its end.
  pointAt(offset: number) {
    const position = this.positionAt(offset);
    return position === null
      ? null
      : this.pointIn(this.getLine(position.line)!, position.offset);
  }

  /// The DOM point at @p offset of @p line, across its search marks.
  pointIn(line: Element, offset: number): Boundary {
    let left = offset;
    const walker = document.createTreeWalker(line, NodeFilter.SHOW_TEXT);
    while (walker.nextNode()) {
      if (left <= (walker.currentNode as Text).data.length) {
        return [walker.currentNode, left];
      }
      left -= (walker.currentNode as Text).data.length;
    }
    return [line, 0];
  }

  /// @p offset into the text as last recorded: what is being composed is in no
  /// transaction yet.
  recordedOffset(offset: number) {
    if (this.unrecorded === null) {
      return offset;
    }
    const written = odr.editing.textDifference(this.unrecorded, this.text());
    if (offset < written.offset + written.inserted.length) {
      return Math.min(offset, written.offset);
    }
    return offset - written.inserted.length + written.deleted.length;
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
    const anchor = this.getPosition(
      selection.anchorNode,
      selection.anchorOffset,
    );
    const focus = this.getPosition(selection.focusNode!, selection.focusOffset);
    if (anchor.line === -1 || focus.line === -1) {
      return null;
    }
    return {
      ranges: [
        {
          anchor: { offset: this.recordedOffset(this.offsetOf(anchor)) },
          focus: { offset: this.recordedOffset(this.offsetOf(focus)) },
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
      const start = self.pointAt(from);
      const end = self.pointAt(to);
      const focus = self.pointAt(range.focus.offset);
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
    const at = last === undefined ? null : this.positionAt(last.focus.offset);
    return {
      ranges,
      caret,
      target: at === null ? null : this.getLine(at.line),
    };
  }

  /// The op @p change is on the wire.
  opOf(change: Change): Op {
    return {
      op: change.type === "insertText" ? "insertText" : "deleteText",
      offset: this.offsetOf(change.position),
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
      const position = this.positionAt(op.offset);
      const change: Change = {
        type: op.op === "insertText" ? "insertText" : "removeText",
        text: op.text,
        position: position!,
      };
      if (
        position === null ||
        (op.op !== "insertText" && op.op !== "deleteText") ||
        (op.op === "deleteText" &&
          this.getText(
            position,
            this.movePosition(position, op.text.length),
          ) !== op.text)
      ) {
        for (let j = applied.length - 1; j >= 0; --j) {
          this.doChange(this.invertChange(applied[j]));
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

  /// The file's whole text, which for a plain file is its whole document.
  text() {
    const result: string[] = [];
    for (
      let line = this.getLine(0);
      line !== null;
      line = this.nextLine(line)
    ) {
      result.push(this.getLineText(line));
    }
    return result.join("\n");
  }

  insertTextAction(text: string) {
    const selection = window.getSelection()!;
    if (selection.rangeCount !== 1) {
      odr.editing.refuse("range", null);
      return;
    }
    const range = selection.getRangeAt(0);
    const position = this.getPosition(range.startContainer, range.startOffset);

    if (
      range.startContainer !== range.endContainer ||
      range.startOffset !== range.endOffset
    ) {
      this.removeTextAction("backward");
    }

    const newPosition = this.insertText(position, text);
    this.pushChange({ type: "insertText", text, position });
    this.placeCursorAt(newPosition);
  }

  adjacentCharacter(position: LinePosition, direction: number): LinePosition {
    const text = this.getLineText(this.getLine(position.line)!);
    const next = odr.editing.characterOffset(text, position.offset, direction);
    return next === position.offset
      ? this.movePosition(position, direction)
      : { line: position.line, offset: next };
  }

  removeTextAction(mode: Direction) {
    const selection = window.getSelection()!;
    if (selection.rangeCount !== 1) {
      odr.editing.refuse("range", null);
      return;
    }
    const range = selection.getRangeAt(0);
    const startPosition = this.getPosition(
      range.startContainer,
      range.startOffset,
    );
    const endPosition = this.getPosition(range.endContainer, range.endOffset);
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

    const removedText = this.getText(from, to);
    this.removeText(from, to);
    this.pushChange({
      type: "removeText",
      text: removedText,
      position: from,
    });
    this.placeCursorAt(from);
  }
}

function shiftedBy(op: Op, caret: number | null): number | null {
  if (caret === null || op.offset >= caret) {
    return caret;
  }
  return op.op === "insertText"
    ? caret + op.text.length
    : Math.max(op.offset, caret - op.text.length);
}

function invertOp(op: Op): Op {
  return {
    op: op.op === "insertText" ? "deleteText" : "insertText",
    offset: op.offset,
    text: op.text,
  };
}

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
        base = editor.text();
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
      return [{ op: "setContent", from: base, text: editor.text() }];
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
      base = editor.text();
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
