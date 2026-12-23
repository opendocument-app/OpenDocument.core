// The lines of a plain text in the page, and places by line and offset. The
// lines sit in chunks, and the first line of each states the number it counts
// from.

import type { Boundary } from "../odr.ts";
import type { LinePosition } from "./ops.ts";

interface LineEdge {
  line: Element | null;
  end: boolean;
}

export class Lines {
  declare textBody: HTMLElement;

  constructor(textBody: HTMLElement) {
    this.textBody = textBody;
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
}
