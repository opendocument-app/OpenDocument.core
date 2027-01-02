// The editing of a plain text: what is typed and composed, undo, and the edits
// of the other participants.

import { browserWrites, statedRange } from "../dom.ts";
import type { Op, SentLog, ShownSelection } from "../odr.ts";
import type { EditSelection, FileTextSelection } from "../../page-api";
import { Installed } from "../lifecycle.ts";
import type { Context } from "../lifecycle.ts";
import { Lines } from "./lines.ts";
import { invertChange, invertOp, offsetBefore, shiftedBy } from "./ops.ts";
import type { Change, LinePosition } from "./ops.ts";

type Direction = "backward" | "forward";

// The deletes whose reach the browser decides.
const rangeDeletes = [
  "deleteContent",
  "deleteByCut",
  "deleteWordBackward",
  "deleteWordForward",
  "deleteSoftLineBackward",
  "deleteHardLineBackward",
  "deleteEntireSoftLine",
];

export class PlainTextEditor extends Installed {
  readonly textBody: HTMLElement;
  readonly lines: Lines;
  past: Change[] = [];
  future: Change[] = [];
  // the text before what the browser is writing itself, null while it is not
  unrecorded: string | null = null;
  readonly sent: SentLog = this.parts.editing.sentLog(invertOp, (ops) =>
    this.applyOps(ops),
  );

  private composing = false;
  // whether the composition took the place of what was selected
  private replacing = false;
  // the text the file holds, which `setContent` replaces: read when editing
  // starts, and again at every save
  private base: string | null = null;

  constructor(context: Context, textBody: HTMLElement) {
    super(context);
    this.textBody = textBody;
    this.lines = new Lines(textBody);
  }

  start() {
    this.listen();
    this.parts.editing.attach({
      enable: () => {
        this.base ??= this.lines.text();
        this.textBody.setAttribute("contenteditable", "true");
      },
      disable: () => {
        this.recordWritten();
        this.textBody.removeAttribute("contenteditable");
      },
      /// One operation or none: a plain file's content is the whole of it.
      operations: () => {
        if (this.past.length === 0 && !this.composed()) {
          return [];
        }
        return [{ op: "setContent", from: this.base, text: this.lines.text() }];
      },
      canUndo: () => this.past.length > 0 || this.composed(),
      canRedo: () => this.future.length > 0,
      undo: () => this.undo(),
      redo: () => this.redo(),
      committed: () => {
        this.base = this.lines.text();
        this.past = [];
        this.future = [];
        this.replacing = false;
        if (this.unrecorded !== null) {
          this.unrecorded = this.base;
        }
      },
      settle: () => {
        this.recordWritten();
      },
      connect: () => {
        this.sent.clear();
      },
      disconnect: () => {
        this.sent.clear();
      },
      acknowledged: this.sent.acknowledged,
      applyRemote: (ops) => this.applyOps(ops),
      presence: () => this.presence(),
      resolveSelection: (selection: FileTextSelection) =>
        this.shownSelection(selection),
      rebase: this.sent.rebase,
      drop: (transaction) => this.sent.drop(transaction),
      reorder: () => this.sent.reorder(),
      rollback: (first) => {
        const taken = this.sent.rollback(first);
        this.parts.editing.changed();
        return taken;
      },
    });
  }

  private listen() {
    this.context.listen(this.textBody, "compositionstart", () => {
      if (!this.api.editing.isEnabled()) {
        return;
      }
      this.recordWritten();
      if (!window.getSelection()!.isCollapsed) {
        this.replacing = this.removeTextAction("backward");
      }
      this.composing = true;
      this.watch();
    });

    this.context.listen(this.textBody, "compositionend", () => {
      this.composing = false;
      this.recordWritten();
    });

    this.context.listen(this.textBody, "input", () => {
      if (this.composing) {
        this.parts.editing.changed();
      } else {
        this.recordWritten();
      }
    });

    this.context.listen(this.textBody, "beforeinput", (event) => {
      if (
        this.api.editing.isEnabled() &&
        (event.isComposing || browserWrites(event))
      ) {
        this.watch();
        return;
      }
      event.preventDefault();

      if (!this.api.editing.isEnabled()) {
        this.parts.editing.refuse("readOnly", null);
        return;
      }

      this.endComposition();
      if (event.inputType === "historyUndo") {
        this.undo();
      } else if (event.inputType === "historyRedo") {
        this.redo();
      } else if (event.inputType === "insertText") {
        this.insertTextAction(event.data!);
      } else if (event.inputType === "insertReplacementText") {
        // a picked suggestion, over the word it replaces
        this.selectTarget(event);
        this.insertTextAction(this.parts.editing.insertedText(event));
      } else if (
        event.inputType === "insertParagraph" ||
        event.inputType === "insertLineBreak"
      ) {
        this.insertTextAction("\n");
      } else if (event.inputType === "deleteContentBackward") {
        this.selectCharacter(event);
        this.removeTextAction("backward");
      } else if (event.inputType === "deleteContentForward") {
        this.selectCharacter(event);
        this.removeTextAction("forward");
      } else if (
        event.inputType === "deleteSoftLineForward" ||
        event.inputType === "deleteHardLineForward"
      ) {
        this.selectToLineEnd(event);
        if (!window.getSelection()!.isCollapsed) {
          this.removeTextAction("forward");
        }
      } else if (rangeDeletes.includes(event.inputType)) {
        this.selectTarget(event);
        if (!window.getSelection()!.isCollapsed) {
          this.removeTextAction("backward");
        }
      } else {
        // a closed list, as the document editor's is: what we cannot record
        // is refused rather than swallowed
        this.parts.editing.refuse("unsupportedEdit", null);
      }
      this.parts.editing.revealCaret();
    });

    this.context.listen(this.textBody, "paste", (event) => {
      event.preventDefault();
      if (!this.api.editing.isEnabled()) {
        this.parts.editing.refuse("readOnly", null);
        return;
      }
      this.endComposition();
      this.insertTextAction(
        event.clipboardData!.getData("text/plain").replace(/\r\n?/g, "\n"),
      );
      this.parts.editing.revealCaret();
    });

    this.context.listen(this.textBody, "drop", (event) => {
      event.preventDefault();
    });

    this.context.listen(this.textBody, "dragover", (event) => {
      event.preventDefault();
    });
  }

  /// Selects what @p event says it changes, if it says so.
  private selectTarget(event: InputEvent) {
    const target = statedRange(event);
    if (target === undefined) {
      return;
    }
    const range = document.createRange();
    range.setStart(target.startContainer, target.startOffset);
    range.setEnd(target.endContainer, target.endOffset);
    window.getSelection()!.removeAllRanges();
    window.getSelection()!.addRange(range);
  }

  /// Selects the character @p event deletes at the caret, which may be several
  /// code points, as a family or a flag. Only within a line: past its end
  /// browsers state different ranges.
  private selectCharacter(event: InputEvent) {
    const target = statedRange(event);
    if (
      target !== undefined &&
      target.startContainer === target.endContainer &&
      target.startContainer.nodeType === 3 &&
      window.getSelection()!.isCollapsed
    ) {
      this.selectTarget(event);
    }
  }

  /// Selects what @p event deletes from the caret to the end of its line, or
  /// the line break where the caret is there. Chromium states a range down into
  /// the next line, so no more than that is taken.
  private selectToLineEnd(event: InputEvent) {
    const selection = window.getSelection()!;
    const target = statedRange(event);
    if (
      selection.rangeCount !== 1 ||
      !selection.isCollapsed ||
      target === undefined
    ) {
      return;
    }
    const focus = () =>
      this.lines.getPosition(selection.focusNode!, selection.focusOffset);
    const caret = focus();
    if (caret.line === -1) {
      return;
    }
    const next = this.lines.movePosition(caret, 1);
    const length = this.lines.getLineText(
      this.lines.getLine(caret.line)!,
    ).length;
    let end = next;
    if (caret.offset < length) {
      end = { line: caret.line, offset: length };
      if (event.inputType === "deleteSoftLineForward") {
        selection.modify("extend", "forward", "lineboundary");
        end = selection.isCollapsed ? next : focus();
      }
    }
    const stated = this.lines.getPosition(
      target.endContainer,
      target.endOffset,
    );
    if (this.lines.offsetOf(stated) < this.lines.offsetOf(end)) {
      end = stated;
    }
    selection.setBaseAndExtent(
      ...this.lines.pointIn(caret),
      ...this.lines.pointIn(end),
    );
  }

  placeCursorAt(position: LinePosition) {
    window.getSelection()!.collapse(...this.lines.pointIn(position));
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
    this.unrecorded ??= this.lines.text();
  }

  /// Records what the browser wrote since `watch`.
  recordWritten() {
    if (this.unrecorded === null) {
      return;
    }
    const before = this.unrecorded;
    const joined = this.replacing;
    this.unrecorded = null;
    this.replacing = false;
    // a browser may take the last line away with its last text
    if (this.lines.getLine(0) === null) {
      const chunk = document.createElement("div");
      chunk.className = "odr-text-lines";
      chunk.appendChild(document.createElement("div"));
      this.textBody.appendChild(chunk);
    }
    const written = this.parts.editing.textDifference(
      before,
      this.lines.text(),
    );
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
      this.pushChange(
        {
          type: "removeText",
          text: written.deleted,
          position,
        },
        joined,
      );
    }
    if (written.inserted !== "") {
      this.pushChange(
        {
          type: "insertText",
          text: written.inserted,
          position,
        },
        joined || written.deleted !== "",
      );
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

  /// @p joined makes it one undo with the change before it.
  pushChange(change: Change, joined = false) {
    change.joined = joined;
    this.past.push(change);
    this.future = [];
    this.send(change, () => {
      this.takeBack(invertChange(change));
      this.past.splice(this.past.lastIndexOf(change), 1);
    });
    this.parts.editing.changed();
  }

  undo() {
    this.endComposition();
    if (this.past.length === 0) {
      return false;
    }
    let change: Change;
    do {
      change = this.past.pop()!;
      this.undoOne(change);
    } while (change.joined);
    this.parts.editing.changed();
    return true;
  }

  private undoOne(change: Change) {
    this.future.push(change);
    this.replay(invertChange(change));
    this.send(invertChange(change), () => {
      this.takeBack(change);
      this.future.splice(this.future.lastIndexOf(change), 1);
      this.past.push(change);
    });
  }

  redo() {
    this.endComposition();
    if (this.future.length === 0) {
      return false;
    }
    do {
      this.redoOne(this.future.pop()!);
    } while (this.future[this.future.length - 1]?.joined);
    this.parts.editing.changed();
    return true;
  }

  private redoOne(change: Change) {
    this.past.push(change);
    this.replay(change);
    this.send(change, () => {
      this.takeBack(invertChange(change));
      this.past.splice(this.past.lastIndexOf(change), 1);
      this.future.push(change);
    });
  }

  // ------------------------------------------------------------- streaming

  /// @p offset into the text as last recorded.
  recordedOffset(offset: number) {
    if (this.unrecorded === null) {
      return offset;
    }
    const written = this.parts.editing.textDifference(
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

  /// Where @p selection shows now, for `remote-marks.ts`.
  shownSelection(selection: FileTextSelection): ShownSelection {
    const ranges: Range[] = [];
    let caret: Range | null = null;
    selection.ranges.forEach((range) => {
      const from = Math.min(range.anchor.offset, range.focus.offset);
      const to = Math.max(range.anchor.offset, range.focus.offset);
      const start = this.lines.pointAt(from);
      const end = this.lines.pointAt(to);
      const focus = this.lines.pointAt(range.focus.offset);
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
    this.sent.remember(this.parts.editing.submit([op]), [op], takeBack);
  }

  /// Applies another participant's @p ops, whole or not at all, keeping the
  /// caret where its text went. The page's own undo history ends there.
  applyOps(ops: Op[]) {
    let caret = this.caretOffset();
    const applied: Change[] = [];
    for (const op of ops) {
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
    this.sent.applied(() => {
      applied.reverse().forEach((change) => {
        this.takeBack(invertChange(change));
      });
    });
    this.past = [];
    this.future = [];
    this.moveCaret(caret);
    this.parts.editing.changed();
    return true;
  }

  insertTextAction(text: string) {
    const selection = window.getSelection()!;
    if (selection.rangeCount !== 1) {
      this.parts.editing.refuse("range", null);
      return;
    }
    const range = selection.getRangeAt(0);
    const position = this.lines.getPosition(
      range.startContainer,
      range.startOffset,
    );

    const replaces = !range.collapsed && this.removeTextAction("backward");

    const newPosition = this.lines.insertText(position, text);
    this.pushChange({ type: "insertText", text, position }, replaces);
    this.placeCursorAt(newPosition);
  }

  adjacentCharacter(position: LinePosition, direction: number): LinePosition {
    const text = this.lines.getLineText(this.lines.getLine(position.line)!);
    const next = this.parts.editing.characterOffset(
      text,
      position.offset,
      direction,
    );
    return next === position.offset
      ? this.lines.movePosition(position, direction)
      : { line: position.line, offset: next };
  }

  /// Whether there was text to remove.
  removeTextAction(mode: Direction) {
    const selection = window.getSelection()!;
    if (selection.rangeCount !== 1) {
      this.parts.editing.refuse("range", null);
      return false;
    }
    const range = selection.getRangeAt(0);
    let from = this.lines.getPosition(range.startContainer, range.startOffset);
    let to = this.lines.getPosition(range.endContainer, range.endOffset);
    if (range.collapsed) {
      if (mode === "forward") {
        to = this.adjacentCharacter(to, 1);
      } else {
        from = this.adjacentCharacter(from, -1);
      }
    }

    if (from.line === to.line && from.offset === to.offset) {
      return false;
    }

    const removedText = this.lines.getText(from, to);
    this.lines.removeText(from, to);
    this.pushChange({
      type: "removeText",
      text: removedText,
      position: from,
    });
    this.placeCursorAt(from);
    return true;
  }
}
