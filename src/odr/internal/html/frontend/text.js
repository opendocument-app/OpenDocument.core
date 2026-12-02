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
    // what this page sent and the session has not answered yet, oldest
    // first, each with how to take it back: `takeBack` until another
    // participant's edit lands after it, then `inverse`, rewritten past it
    this.sent = [];

    var self = this;

    this.textBody.addEventListener("beforeinput", function (event) {
      event.preventDefault();

      if (!odr.editing.isEnabled()) {
        odr.editing.refuse("readOnly", null);
        return;
      }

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
      self.insertTextAction(event.clipboardData.getData("text/plain"));
    });

    this.textBody.addEventListener("drop", function (event) {
      event.preventDefault();
    });

    this.textBody.addEventListener("dragover", function (event) {
      event.preventDefault();
    });
  }

  TextEditor.prototype.isLine = function (node) {
    return node.parentNode !== null && node.parentNode.parentNode === this.textBody;
  };

  TextEditor.prototype.nextLine = function (line) {
    if (line.nextElementSibling !== null) {
      return line.nextElementSibling;
    }
    var chunk = line.parentNode.nextElementSibling;
    return chunk !== null ? chunk.firstElementChild : null;
  };

  TextEditor.prototype.previousLine = function (line) {
    if (line.previousElementSibling !== null) {
      return line.previousElementSibling;
    }
    var chunk = line.parentNode.previousElementSibling;
    return chunk !== null ? chunk.lastElementChild : null;
  };

  // Ignore formatting whitespace nodes when indexing lines.
  // Measure offsets from the line ancestor, including nested search marks.
  TextEditor.prototype.getPosition = function (container, offset) {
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
    for (var chunk = this.textBody.firstElementChild; chunk !== null; ) {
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
      String(start).length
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
          originalText.slice(position.offset)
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
          line.nextElementSibling
        );
        line = line.nextElementSibling;
      }

      if (i === 0) {
        this.setLineText(line, originalText.slice(0, position.offset) + textLines[i]);
      } else if (i === textLines.length - 1) {
        this.setLineText(line, textLines[i] + originalText.slice(position.offset));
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
        this.getLineText(lastLine).slice(to.offset)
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
    var line = this.getLine(position.line);
    var range = document.createRange();
    range.setStart(line.firstChild, position.offset);
    range.setEnd(line.firstChild, position.offset);
    range.collapse(true);

    var selection = window.getSelection();
    selection.removeAllRanges();
    selection.addRange(range);
  };

  TextEditor.prototype.doChange = function (change) {
    if (change.type === "insertText") {
      this.insertText(change.position, change.text);
    } else if (change.type === "removeText") {
      this.removeText(
        change.position,
        this.movePosition(change.position, change.text.length)
      );
    }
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
      self.doChange(self.invertChange(change));
      self.past.splice(self.past.lastIndexOf(change), 1);
    });
    odr.editing.changed();
  };

  TextEditor.prototype.undo = function () {
    if (this.past.length === 0) {
      return false;
    }
    var self = this;
    var change = this.past.pop();
    this.future.push(change);
    this.doChange(this.invertChange(change));
    this.send(this.invertChange(change), function () {
      self.doChange(change);
      self.future.splice(self.future.lastIndexOf(change), 1);
      self.past.push(change);
    });
    odr.editing.changed();
    return true;
  };

  TextEditor.prototype.redo = function () {
    if (this.future.length === 0) {
      return false;
    }
    var self = this;
    var change = this.future.pop();
    this.past.push(change);
    this.doChange(change);
    this.send(change, function () {
      self.doChange(self.invertChange(change));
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
    for (var line = this.getLine(0); line !== null; line = this.nextLine(line)) {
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
    if (position === null) {
      return null;
    }
    var line = this.getLine(position.line);
    var left = position.offset;
    var walker = document.createTreeWalker(line, NodeFilter.SHOW_TEXT);
    while (walker.nextNode()) {
      if (left <= walker.currentNode.data.length) {
        return [walker.currentNode, left];
      }
      left -= walker.currentNode.data.length;
    }
    return [line, 0];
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
        { anchor: { offset: this.offsetOf(anchor) }, focus: { offset: this.offsetOf(focus) } },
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
    return { ranges: ranges, caret: caret, target: at === null ? null : this.getLine(at.line) };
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
    var transaction = odr.editing.submit([op]);
    if (transaction !== null) {
      this.sent.push({
        transaction: transaction,
        takeBack: takeBack,
        inverse: [invertOp(op)],
      });
    }
  };

  /// Applies another participant's @p ops, whole or not at all, keeping the
  /// caret where its text went. The page's own undo history ends there.
  TextEditor.prototype.applyOps = function (ops) {
    var selection = window.getSelection();
    var caret = null;
    if (selection.rangeCount === 1 && this.textBody.contains(selection.anchorNode)) {
      var at = this.getPosition(selection.anchorNode, selection.anchorOffset);
      caret = at.line === -1 ? null : this.offsetOf(at);
    }
    var applied = [];
    for (var i = 0; i < ops.length; ++i) {
      var op = ops[i];
      var position = this.positionAt(op.offset);
      var change = { type: op.op === "insertText" ? "insertText" : "removeText", text: op.text, position: position };
      if (
        position === null ||
        (op.op !== "insertText" && op.op !== "deleteText") ||
        (op.op === "deleteText" &&
          this.getText(position, this.movePosition(position, op.text.length)) !== op.text)
      ) {
        for (var j = applied.length - 1; j >= 0; --j) {
          this.doChange(this.invertChange(applied[j]));
        }
        return false;
      }
      this.doChange(change);
      applied.push(change);
      if (caret !== null && op.offset < caret) {
        caret =
          op.op === "insertText"
            ? caret + op.text.length
            : Math.max(op.offset, caret - op.text.length);
      }
    }
    this.past = [];
    this.future = [];
    if (caret !== null) {
      var restored = this.positionAt(caret);
      if (restored !== null && this.getLine(restored.line).firstChild !== null) {
        this.placeCursorAt(restored);
      }
    }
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
      console.log("Multiple selection ranges, not supported");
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
      console.log("Multiple selection ranges, not supported");
      return;
    }
    var range = selection.getRangeAt(0);
    var startPosition = this.getPosition(range.startContainer, range.startOffset);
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
      console.log("No text to remove");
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
      textBody.removeAttribute("contenteditable");
    },
    /// One operation or none: a plain file's content is the whole of it.
    operations: function () {
      if (editor.past.length === 0) {
        return [];
      }
      return [{ op: "setContent", from: base, text: editor.text() }];
    },
    canUndo: function () {
      return editor.past.length > 0;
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
    },
    connect: function () {
      editor.sent = [];
    },
    disconnect: function () {
      editor.sent = [];
    },
    acknowledged: function (transaction) {
      editor.sent = editor.sent.filter(function (entry) {
        return entry.transaction > transaction;
      });
    },
    applyRemote: function (ops) {
      return editor.applyOps(ops);
    },
    presence: function () {
      return editor.presence();
    },
    resolveSelection: function (selection) {
      return editor.shownSelection(selection);
    },
    /// The take-back of @p event's transaction, its inverse rewritten past
    /// the ops another participant's edit ran as after it.
    rebase: function (event) {
      var inverse = [];
      var at = -1;
      for (var i = editor.sent.length - 1; i >= 0; --i) {
        if (editor.sent[i].transaction === event.transaction) {
          inverse = inverse.concat(editor.sent[i].inverse);
          editor.sent.splice(i, 1);
          at = i;
        }
      }
      if (at === -1) {
        return;
      }
      var moved = event.transform(inverse, event.ops, true);
      editor.sent.splice(at, 0, {
        transaction: event.transaction,
        takeBack: null,
        inverse: moved === null || moved.conflict ? null : moved.ops,
      });
    },
    /// Takes back what the refused @p transactions sent, newest first.
    rollback: function (transactions) {
      var taken = true;
      for (var i = editor.sent.length - 1; i >= 0; --i) {
        var entry = editor.sent[i];
        if (transactions.indexOf(entry.transaction) !== -1) {
          editor.sent.splice(i, 1);
          if (entry.takeBack !== null) {
            entry.takeBack();
          } else if (entry.inverse === null || !editor.applyOps(entry.inverse)) {
            taken = false;
          }
        }
      }
      odr.editing.changed();
      return taken;
    },
  });
})();
