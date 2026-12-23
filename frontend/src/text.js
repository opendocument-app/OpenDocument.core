// The plain-text editor, which attaches to `odr.editing` like every other
// format's. The lines sit in chunks, and the first line of each states the
// number it counts from. See `docs/design/txt-editing.md`.
(function () {
  "use strict";

  var odr = (window.odr = window.odr || {});

  function TextEditor(textBody) {
    this.textBody = textBody;
    this.past = [];
    this.future = [];
    // the text before what the browser is writing itself, null while it is not
    this.unrecorded = null;
    this.composing = false;
    var self = this;
    this.sent = odr.editing.sentLog(invertOp, function (ops) {
      return self.applyOps(ops);
    });

    this.textBody.addEventListener("compositionstart", function () {
      if (!odr.editing.isEnabled()) {
        return;
      }
      self.recordWritten();
      if (!window.getSelection().isCollapsed) {
        self.removeTextAction("backward");
      }
      self.composing = true;
      self.watch();
    });

    this.textBody.addEventListener("compositionend", function () {
      self.composing = false;
      self.recordWritten();
    });

    this.textBody.addEventListener("input", function () {
      if (self.composing) {
        odr.editing.changed();
      } else {
        self.recordWritten();
      }
    });

    this.textBody.addEventListener("beforeinput", function (event) {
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
        self.insertTextAction(event.data);
      } else if (event.inputType === "insertReplacementText") {
        // a picked suggestion, over the word it replaces
        var target = event.getTargetRanges()[0];
        if (target !== undefined) {
          var range = document.createRange();
          range.setStart(target.startContainer, target.startOffset);
          range.setEnd(target.endContainer, target.endOffset);
          window.getSelection().removeAllRanges();
          window.getSelection().addRange(range);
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

    this.textBody.addEventListener("paste", function (event) {
      event.preventDefault();
      if (!odr.editing.isEnabled()) {
        odr.editing.refuse("readOnly", null);
        return;
      }
      self.endComposition();
      self.insertTextAction(
        event.clipboardData.getData("text/plain").replace(/\r\n?/g, "\n"),
      );
    });

    this.textBody.addEventListener("drop", function (event) {
      event.preventDefault();
    });

    this.textBody.addEventListener("dragover", function (event) {
      event.preventDefault();
    });
  }

  TextEditor.prototype.isLine = function (node) {
    return (
      node.parentNode !== null && node.parentNode.parentNode === this.textBody
    );
  };

  TextEditor.prototype.nextLine = function (line) {
    if (line.nextElementSibling !== null) {
      return line.nextElementSibling;
    }
    var chunk = line.parentNode.nextElementSibling;
    while (chunk !== null && chunk.firstElementChild === null) {
      chunk = chunk.nextElementSibling;
    }
    return chunk !== null ? chunk.firstElementChild : null;
  };

  TextEditor.prototype.previousLine = function (line) {
    if (line.previousElementSibling !== null) {
      return line.previousElementSibling;
    }
    var chunk = line.parentNode.previousElementSibling;
    while (chunk !== null && chunk.lastElementChild === null) {
      chunk = chunk.previousElementSibling;
    }
    return chunk !== null ? chunk.lastElementChild : null;
  };

  /// The line a point between lines or chunks leads, or the last one.
  TextEditor.prototype.lineFrom = function (container, offset) {
    var child = container.childNodes[offset] || null;
    while (child !== null && child.nodeType !== 1) {
      child = child.nextSibling;
    }
    if (child !== null) {
      return {
        line: container === this.textBody ? child.firstElementChild : child,
        end: false,
      };
    }
    var chunk =
      container === this.textBody ? container.lastElementChild : container;
    return { line: chunk && chunk.lastElementChild, end: true };
  };

  // Ignore formatting whitespace nodes when indexing lines.
  // Measure offsets from the line ancestor, including nested search marks.
  TextEditor.prototype.getPosition = function (container, offset) {
    if (
      container === this.textBody ||
      (container.parentNode === this.textBody && container.nodeType === 1)
    ) {
      var at = this.lineFrom(container, offset);
      if (at.line) {
        return this.getPosition(
          at.line,
          at.end ? at.line.childNodes.length : 0,
        );
      }
    }
    var line = container;
    while (line !== null && !this.isLine(line)) {
      line = line.parentNode;
    }
    if (line === null) {
      return { line: -1, offset: offset };
    }
    var lineNr = Array.prototype.indexOf.call(line.parentNode.children, line);
    for (
      var chunk = line.parentNode.previousElementSibling;
      chunk !== null;
      chunk = chunk.previousElementSibling
    ) {
      lineNr += chunk.childElementCount;
    }
    var range = document.createRange();
    range.selectNodeContents(line);
    range.setEnd(container, offset);
    return { line: lineNr, offset: range.toString().length };
  };

  TextEditor.prototype.getLine = function (lineNr) {
    var chunks = this.textBody.children;
    for (var i = 0; i < chunks.length; ++i) {
      if (lineNr < chunks[i].childElementCount) {
        return chunks[i].children[lineNr];
      }
      lineNr -= chunks[i].childElementCount;
    }
    return null;
  };

  /// Where each chunk counts from, and the digits of the gutter, after an
  /// edit added or removed lines. A chunk with no line left goes, because it
  /// would keep its height.
  TextEditor.prototype.renumber = function () {
    var start = 0;
    for (var chunk = this.textBody.firstElementChild; chunk !== null;) {
      var next = chunk.nextElementSibling;
      if (chunk.childElementCount === 0) {
        this.textBody.removeChild(chunk);
      } else {
        chunk.firstElementChild.style.counterReset = "odr-line " + start;
        start += chunk.childElementCount;
      }
      chunk = next;
    }
    this.textBody.parentNode.style.setProperty(
      "--odr-text-digits",
      String(start).length,
    );
  };

  TextEditor.prototype.getLineText = function (line) {
    return line.textContent;
  };

  TextEditor.prototype.setLineText = function (line, text) {
    line.textContent = text;
    if (text === "") {
      line.appendChild(document.createElement("br"));
    }
  };

  // Counts a line break as one character.
  TextEditor.prototype.movePosition = function (position, delta) {
    var remainingDelta = Math.abs(delta);
    var sign = delta >= 0 ? 1 : -1;

    var lineNr = position.line;
    var offset = position.offset;
    var line = this.getLine(lineNr);
    var lineLength = this.getLineText(line).length;

    while (true) {
      var remaining = sign > 0 ? lineLength - offset : offset;
      var step = Math.min(remaining, remainingDelta);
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

    return { line: lineNr, offset: offset };
  };

  TextEditor.prototype.getText = function (from, to) {
    var result = "";
    var line = this.getLine(from.line);
    for (var lineNr = from.line; lineNr <= to.line; ++lineNr) {
      if (lineNr > from.line) {
        result += "\n";
        line = this.nextLine(line);
      }
      var lineText = this.getLineText(line);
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
  };

  TextEditor.prototype.insertText = function (position, text) {
    var textLines = text.split("\n");

    var line = this.getLine(position.line);
    var originalText = this.getLineText(line);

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

    for (var i = 0; i < textLines.length; ++i) {
      if (i > 0) {
        line.parentNode.insertBefore(
          document.createElement("div"),
          line.nextElementSibling,
        );
        line = line.nextElementSibling;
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
  };

  TextEditor.prototype.removeText = function (from, to) {
    var firstLine = this.getLine(from.line);
    var lastLine = this.getLine(to.line);

    this.setLineText(
      firstLine,
      this.getLineText(firstLine).slice(0, from.offset) +
        this.getLineText(lastLine).slice(to.offset),
    );

    for (var lineNr = from.line + 1; lineNr <= to.line; ++lineNr) {
      var removed = this.nextLine(firstLine);
      var chunk = removed.parentNode;
      chunk.removeChild(removed);
      if (chunk.childElementCount === 0) {
        chunk.remove();
      }
    }
    this.renumber();
  };

  TextEditor.prototype.placeCursorAt = function (position) {
    var point = this.pointIn(this.getLine(position.line), position.offset);
    var range = document.createRange();
    range.setStart(point[0], point[1]);
    range.collapse(true);

    var selection = window.getSelection();
    selection.removeAllRanges();
    selection.addRange(range);
  };

  TextEditor.prototype.doChange = function (change) {
    if (change.type === "insertText") {
      return this.insertText(change.position, change.text);
    }
    this.removeText(
      change.position,
      this.movePosition(change.position, change.text.length),
    );
    return change.position;
  };

  /// Does @p change and puts the caret where it ends, if it is in the text.
  TextEditor.prototype.replay = function (change) {
    var inText = this.caretOffset() !== null;
    var end = this.doChange(change);
    if (inText) {
      this.moveCaret(this.offsetOf(end));
    }
  };

  /// Does @p change as another's edit is done: the caret stays by its text.
  TextEditor.prototype.takeBack = function (change) {
    var caret = this.caretOffset();
    var op = this.opOf(change);
    this.doChange(change);
    this.moveCaret(shiftedBy(op, caret));
  };

  /// The caret as an offset into the whole text, null outside it.
  TextEditor.prototype.caretOffset = function () {
    var selection = window.getSelection();
    if (
      selection.rangeCount !== 1 ||
      !this.textBody.contains(selection.anchorNode)
    ) {
      return null;
    }
    var at = this.getPosition(selection.anchorNode, selection.anchorOffset);
    return at.line === -1 ? null : this.offsetOf(at);
  };

  function shiftedBy(op, caret) {
    if (caret === null || op.offset >= caret) {
      return caret;
    }
    return op.op === "insertText"
      ? caret + op.text.length
      : Math.max(op.offset, caret - op.text.length);
  }

  /// Puts the caret at @p offset, null for nowhere. A selection in the text
  /// would focus it, so what had the focus gets it back.
  TextEditor.prototype.moveCaret = function (offset) {
    var position = offset === null ? null : this.positionAt(offset);
    if (position === null || this.getLine(position.line).firstChild === null) {
      return;
    }
    var focused = document.activeElement;
    this.placeCursorAt(position);
    if (focused === null || focused === document.body) {
      this.textBody.blur();
    } else if (focused !== document.activeElement) {
      focused.focus({ preventScroll: true });
    }
  };

  // ------------------------------------------------- what the browser writes

  /// Keeps the text as it is ahead of an input that cannot be cancelled.
  TextEditor.prototype.watch = function () {
    if (this.unrecorded === null) {
      this.unrecorded = this.text();
    }
  };

  /// Records what the browser wrote since `watch`.
  TextEditor.prototype.recordWritten = function () {
    if (this.unrecorded === null) {
      return;
    }
    var before = this.unrecorded;
    this.unrecorded = null;
    // a browser may take the last line away with its last text
    if (this.getLine(0) === null) {
      var chunk = document.createElement("div");
      chunk.className = "odr-text-lines";
      chunk.appendChild(document.createElement("div"));
      this.textBody.appendChild(chunk);
    }
    var written = odr.editing.textDifference(before, this.text());
    if (written.deleted === "" && written.inserted === "") {
      return;
    }
    var position = this.positionAt(written.offset);
    var line = this.getLine(position.line);
    if (line.firstChild === null) {
      this.setLineText(line, "");
      this.placeCursorAt(position);
    }
    this.renumber();
    if (written.deleted !== "") {
      this.pushChange({
        type: "removeText",
        text: written.deleted,
        position: position,
      });
    }
    if (written.inserted !== "") {
      this.pushChange({
        type: "insertText",
        text: written.inserted,
        position: position,
      });
    }
  };

  /// Records a composition a scripted edit is about to cut short, which the
  /// browser ends without a `compositionend`.
  TextEditor.prototype.endComposition = function () {
    this.composing = false;
    this.recordWritten();
  };

  TextEditor.prototype.composed = function () {
    return this.unrecorded !== null && this.unrecorded !== this.text();
  };

  TextEditor.prototype.invertChange = function (change) {
    return {
      type: change.type === "insertText" ? "removeText" : "insertText",
      text: change.text,
      position: change.position,
    };
  };

  TextEditor.prototype.pushChange = function (change) {
    var self = this;
    this.past.push(change);
    this.future = [];
    this.send(change, function () {
      self.takeBack(self.invertChange(change));
      self.past.splice(self.past.lastIndexOf(change), 1);
    });
    odr.editing.changed();
  };

  TextEditor.prototype.undo = function () {
    this.endComposition();
    if (this.past.length === 0) {
      return false;
    }
    var self = this;
    var change = this.past.pop();
    this.future.push(change);
    this.replay(this.invertChange(change));
    this.send(this.invertChange(change), function () {
      self.takeBack(change);
      self.future.splice(self.future.lastIndexOf(change), 1);
      self.past.push(change);
    });
    odr.editing.changed();
    return true;
  };

  TextEditor.prototype.redo = function () {
    this.endComposition();
    if (this.future.length === 0) {
      return false;
    }
    var self = this;
    var change = this.future.pop();
    this.past.push(change);
    this.replay(change);
    this.send(change, function () {
      self.takeBack(self.invertChange(change));
      self.past.splice(self.past.lastIndexOf(change), 1);
      self.future.push(change);
    });
    odr.editing.changed();
    return true;
  };

  // ------------------------------------------------------------- streaming

  /// Where @p position falls in the whole text, a line break counting one,
  /// in UTF-16 code units as the ops count.
  TextEditor.prototype.offsetOf = function (position) {
    var offset = position.offset;
    var line = this.getLine(0);
    for (var lineNr = 0; lineNr < position.line; ++lineNr) {
      offset += this.getLineText(line).length + 1;
      line = this.nextLine(line);
    }
    return offset;
  };

  /// The position @p offset of the whole text falls at; null past its end.
  TextEditor.prototype.positionAt = function (offset) {
    var lineNr = 0;
    for (
      var line = this.getLine(0);
      line !== null;
      line = this.nextLine(line)
    ) {
      var length = this.getLineText(line).length;
      if (offset <= length) {
        return { line: lineNr, offset: offset };
      }
      offset -= length + 1;
      ++lineNr;
    }
    return null;
  };

  /// The DOM point at @p offset into the whole text, null past its end.
  TextEditor.prototype.pointAt = function (offset) {
    var position = this.positionAt(offset);
    return position === null
      ? null
      : this.pointIn(this.getLine(position.line), position.offset);
  };

  /// The DOM point at @p offset of @p line, across its search marks.
  TextEditor.prototype.pointIn = function (line, offset) {
    var left = offset;
    var walker = document.createTreeWalker(line, NodeFilter.SHOW_TEXT);
    while (walker.nextNode()) {
      if (left <= walker.currentNode.data.length) {
        return [walker.currentNode, left];
      }
      left -= walker.currentNode.data.length;
    }
    return [line, 0];
  };

  /// @p offset into the text as last recorded: what is being composed is in no
  /// transaction yet.
  TextEditor.prototype.recordedOffset = function (offset) {
    if (this.unrecorded === null) {
      return offset;
    }
    var written = odr.editing.textDifference(this.unrecorded, this.text());
    if (offset < written.offset + written.inserted.length) {
      return Math.min(offset, written.offset);
    }
    return offset - written.inserted.length + written.deleted.length;
  };

  /// The local selection as offsets into the whole text, null outside it.
  TextEditor.prototype.presence = function () {
    var selection = window.getSelection();
    if (
      selection === null ||
      selection.anchorNode === null ||
      !this.textBody.contains(selection.anchorNode) ||
      !this.textBody.contains(selection.focusNode)
    ) {
      return null;
    }
    var anchor = this.getPosition(selection.anchorNode, selection.anchorOffset);
    var focus = this.getPosition(selection.focusNode, selection.focusOffset);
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
  };

  /// Where @p selection shows now, for `odr.highlight`.
  TextEditor.prototype.shownSelection = function (selection) {
    var ranges = [];
    var caret = null;
    var self = this;
    selection.ranges.forEach(function (range) {
      var from = Math.min(range.anchor.offset, range.focus.offset);
      var to = Math.max(range.anchor.offset, range.focus.offset);
      var start = self.pointAt(from);
      var end = self.pointAt(to);
      var focus = self.pointAt(range.focus.offset);
      if (start === null || end === null) {
        return;
      }
      caret = document.createRange();
      caret.setStart(focus[0], focus[1]);
      if (from < to) {
        var tinted = document.createRange();
        tinted.setStart(start[0], start[1]);
        tinted.setEnd(end[0], end[1]);
        ranges.push(tinted);
      }
    });
    var last = selection.ranges[selection.ranges.length - 1];
    var at = last === undefined ? null : this.positionAt(last.focus.offset);
    return {
      ranges: ranges,
      caret: caret,
      target: at === null ? null : this.getLine(at.line),
    };
  };

  /// The op @p change is on the wire.
  TextEditor.prototype.opOf = function (change) {
    return {
      op: change.type === "insertText" ? "insertText" : "deleteText",
      offset: this.offsetOf(change.position),
      text: change.text,
    };
  };

  /// Sends @p change while connected, with how to take it back.
  TextEditor.prototype.send = function (change, takeBack) {
    var op = this.opOf(change);
    this.sent.remember(odr.editing.submit([op]), [op], takeBack);
  };

  /// Applies another participant's @p ops, whole or not at all, keeping the
  /// caret where its text went. The page's own undo history ends there.
  TextEditor.prototype.applyOps = function (ops) {
    var caret = this.caretOffset();
    var applied = [];
    for (var i = 0; i < ops.length; ++i) {
      var op = ops[i];
      var position = this.positionAt(op.offset);
      var change = {
        type: op.op === "insertText" ? "insertText" : "removeText",
        text: op.text,
        position: position,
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
        for (var j = applied.length - 1; j >= 0; --j) {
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
  };

  function invertOp(op) {
    return {
      op: op.op === "insertText" ? "deleteText" : "insertText",
      offset: op.offset,
      text: op.text,
    };
  }

  /// The file's whole text, which for a plain file is its whole document.
  TextEditor.prototype.text = function () {
    var result = [];
    for (
      var line = this.getLine(0);
      line !== null;
      line = this.nextLine(line)
    ) {
      result.push(this.getLineText(line));
    }
    return result.join("\n");
  };

  TextEditor.prototype.insertTextAction = function (text) {
    var selection = window.getSelection();
    if (selection.rangeCount !== 1) {
      odr.editing.refuse("range", null);
      return;
    }
    var range = selection.getRangeAt(0);
    var position = this.getPosition(range.startContainer, range.startOffset);

    if (
      range.startContainer !== range.endContainer ||
      range.startOffset !== range.endOffset
    ) {
      this.removeTextAction("backward");
    }

    var newPosition = this.insertText(position, text);
    this.pushChange({ type: "insertText", text: text, position: position });
    this.placeCursorAt(newPosition);
  };

  TextEditor.prototype.adjacentCharacter = function (position, direction) {
    var text = this.getLineText(this.getLine(position.line));
    var next = odr.editing.characterOffset(text, position.offset, direction);
    return next === position.offset
      ? this.movePosition(position, direction)
      : { line: position.line, offset: next };
  };

  TextEditor.prototype.removeTextAction = function (mode) {
    var selection = window.getSelection();
    if (selection.rangeCount !== 1) {
      odr.editing.refuse("range", null);
      return;
    }
    var range = selection.getRangeAt(0);
    var startPosition = this.getPosition(
      range.startContainer,
      range.startOffset,
    );
    var endPosition = this.getPosition(range.endContainer, range.endOffset);
    var isSelected =
      range.startContainer !== range.endContainer ||
      range.startOffset !== range.endOffset;

    var from = isSelected
      ? startPosition
      : mode === "forward"
        ? startPosition
        : this.adjacentCharacter(startPosition, -1);
    var to = isSelected
      ? endPosition
      : mode === "forward"
        ? this.adjacentCharacter(endPosition, 1)
        : endPosition;

    if (from.line === to.line && from.offset === to.offset) {
      return;
    }

    var removedText = this.getText(from, to);
    this.removeText(from, to);
    this.pushChange({
      type: "removeText",
      text: removedText,
      position: from,
    });
    this.placeCursorAt(from);
  };

  var textBody = document.querySelector(".odr-text-body");
  if (!textBody) {
    return;
  }
  var editor = new TextEditor(textBody);
  // the text the file holds, which `setContent` replaces: read when editing
  // starts, and again at every save
  var base = null;

  odr.editing.attach({
    enable: function () {
      if (base === null) {
        base = editor.text();
      }
      textBody.setAttribute("contenteditable", "true");
    },
    disable: function () {
      editor.recordWritten();
      textBody.removeAttribute("contenteditable");
    },
    /// One operation or none: a plain file's content is the whole of it.
    operations: function () {
      if (editor.past.length === 0 && !editor.composed()) {
        return [];
      }
      return [{ op: "setContent", from: base, text: editor.text() }];
    },
    canUndo: function () {
      return editor.past.length > 0 || editor.composed();
    },
    canRedo: function () {
      return editor.future.length > 0;
    },
    undo: function () {
      return editor.undo();
    },
    redo: function () {
      return editor.redo();
    },
    committed: function () {
      base = editor.text();
      editor.past = [];
      editor.future = [];
      if (editor.unrecorded !== null) {
        editor.unrecorded = base;
      }
    },
    settle: function () {
      editor.recordWritten();
    },
    connect: function () {
      editor.sent.clear();
    },
    disconnect: function () {
      editor.sent.clear();
    },
    acknowledged: editor.sent.acknowledged,
    applyRemote: function (ops) {
      return editor.applyOps(ops);
    },
    presence: function () {
      return editor.presence();
    },
    resolveSelection: function (selection) {
      return editor.shownSelection(selection);
    },
    rebase: editor.sent.rebase,
    rollback: function (transactions) {
      var taken = editor.sent.rollback(transactions);
      odr.editing.changed();
      return taken;
    },
  });
})();
