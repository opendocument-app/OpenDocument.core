// Where the voice is, drawn over the page and kept in view.

import { elementOf, typingIn } from "../dom.ts";
import type { Utterance } from "./utterances.ts";
import { Part } from "../lifecycle.ts";
import type { Stop } from "../lifecycle.ts";
import type { Port } from "../base/port.ts";
import type { ReadAloud } from "./read-aloud.ts";

// the reader's own scroll wins over following the voice for this long
const SCROLLED_AWAY = 5000;

function inView(range: Range, port: Port) {
  const rects = range.getClientRects();
  if (rects.length === 0) {
    return false;
  }
  const rect = rects[0];
  return (
    (rect.width > 0 || rect.height > 0) &&
    rect.top >= port.top &&
    rect.bottom <= port.bottom &&
    rect.left >= port.left &&
    rect.right <= port.right
  );
}

export class Painting extends Part<ReadAloud> {
  private readonly tints =
    typeof CSS !== "undefined" &&
    CSS.highlights !== undefined &&
    typeof Highlight === "function";

  private layer: HTMLElement | null = null;
  private frame: Stop | null = null;
  private scrolledAt = -Infinity;

  /// Where the pages a paginated view projects show @p range of its source,
  /// null where they do not yet.
  private shown(range: Range): Range | null {
    const view = this.parts.fragments;
    if (!view?.active() || !view.source.contains(range.startContainer)) {
      return range;
    }
    const start = view.sourcePoint(range.startContainer, range.startOffset);
    const end = view.sourcePoint(range.endContainer, range.endOffset);
    const from = start && view.viewPoint(start);
    const to = end && view.viewPoint(end);
    if (!from || !to) {
      return null;
    }
    const result = document.createRange();
    result.setStart(from[0], from[1]);
    result.setEnd(to[0], to[1]);
    return result;
  }

  /// The DOM ranges `[begin, end)` of @p utterance covers, as shown: one
  /// for each node it came from, so what lies between, a list's marker or
  /// the space between two lines, is not painted.
  private rangesOf(utterance: Utterance, begin: number, end: number) {
    const from = utterance.from + begin;
    const to = Math.min(utterance.from + end, utterance.to);
    const ranges: Range[] = [];
    utterance.block.pieces.forEach((piece) => {
      const node = piece.node;
      if (!node?.isConnected || piece.end <= from || piece.begin >= to) {
        return;
      }
      const range = document.createRange();
      if (node.nodeType === Node.TEXT_NODE) {
        // a search or an edit may have cut it since
        const at = (offset: number) =>
          Math.min(offset - piece.begin, node.nodeValue!.length);
        range.setStart(node, at(Math.max(from, piece.begin)));
        range.setEnd(node, at(Math.min(to, piece.end)));
      } else {
        range.selectNode(node);
      }
      const shown = this.shown(range);
      if (shown !== null) {
        ranges.push(shown);
      }
    });
    return ranges;
  }

  /// The page's highlights are of all its documents.
  private nameOf(key: string) {
    return this.context.whole
      ? `odr-read-${key}`
      : `odr-read-${this.context.id}-${key}`;
  }

  private ensureLayer(): HTMLElement {
    if (this.layer !== null) {
      return this.layer;
    }
    const style = document.createElement("style");
    style.textContent =
      `@media screen{::highlight(${this.nameOf("block")}){background-color:rgba(255,213,0,.25)}` +
      `::highlight(${this.nameOf("word")}){background-color:rgba(255,170,0,.55)}}` +
      "@media print{.odr-read-layer{display:none}}" +
      ".odr-read-layer{position:fixed;left:0;top:0;right:0;bottom:0;pointer-events:none;overflow:hidden;z-index:2147483645}" +
      ".odr-read-box{position:absolute;box-sizing:border-box;border-radius:2px;background:rgba(255,213,0,.25)}" +
      ".odr-read-box.odr-read-cell{background:none;border:2px solid rgb(255,170,0)}";
    document.head.appendChild(style);
    this.context.own(() => style.remove());
    // past `<body>`, the editable root, and fixed, so a scroll only moves
    // what is placed in it
    const layer = document.createElement("div");
    layer.className = "odr-read-layer";
    layer.setAttribute("aria-hidden", "true");
    document.documentElement.appendChild(layer);
    this.context.own(() => layer.remove());
    return (this.layer = layer);
  }

  private paint(key: string, ranges: Range[]) {
    if (ranges.length === 0) {
      CSS.highlights.delete(this.nameOf(key));
      return;
    }
    const highlight = new Highlight();
    ranges.forEach((range) => highlight.add(range));
    CSS.highlights.set(this.nameOf(key), highlight);
  }

  private place(rect: DOMRect, clazz: string) {
    if (rect.width === 0 && rect.height === 0) {
      return;
    }
    const box = document.createElement("div");
    box.className = clazz;
    box.style.left = `${rect.left}px`;
    box.style.top = `${rect.top}px`;
    box.style.width = `${rect.width}px`;
    box.style.height = `${rect.height}px`;
    this.layer!.appendChild(box);
  }

  /// Paints the block and the word. A sheet's cell is outlined as a selection
  /// is, and the block boxed where the browser paints no highlight.
  private readonly draw = () => {
    this.frame = null;
    const utterance = this.owner.reading?.current;
    if (!utterance) {
      return;
    }
    const layer = this.ensureLayer();
    const block = this.rangesOf(utterance, 0, utterance.text.length);
    const cell = utterance.block.owners[0].closest(".odr-sheet td");
    const rects = this.tints
      ? []
      : block.map((range) => Array.from(range.getClientRects()));
    const outline = cell?.getBoundingClientRect();
    this.context.port.clip(layer);
    layer.textContent = "";
    if (this.tints) {
      const word = utterance.word;
      this.paint("block", block);
      this.paint(
        "word",
        word === null ? [] : this.rangesOf(utterance, ...word),
      );
    }
    if (outline) {
      this.place(outline, "odr-read-box odr-read-cell");
    }
    rects.forEach((each) => {
      each.forEach((rect) => this.place(rect, "odr-read-box"));
    });
  };

  schedule() {
    this.frame ??= this.context.frame(this.draw);
  }

  clear() {
    if (this.frame !== null) {
      this.frame();
      this.frame = null;
    }
    if (this.tints) {
      this.paint("block", []);
      this.paint("word", []);
    }
    if (this.layer !== null) {
      this.layer.textContent = "";
    }
  }

  private readonly scrolled = (event: Event) => {
    if (this.context.reaches(event.target)) {
      this.scrolledAt = Date.now();
    }
  };

  /// Brings `[begin, end)` of @p utterance into view, turning to its page,
  /// unless the reader scrolled away a moment ago.
  follow(utterance: Utterance, begin: number, end: number) {
    if (Date.now() - this.scrolledAt < SCROLLED_AWAY) {
      return;
    }
    const range = this.rangesOf(utterance, begin, end)[0];
    if (range === undefined || inView(range, this.context.port)) {
      return;
    }
    const node = range.startContainer;
    const element = elementOf(node.childNodes[range.startOffset] ?? node);
    if (element === null) {
      return;
    }
    // a page a single-page layout hides, or a chunk not laid out
    this.parts.chunks?.show(element);
    if (!inView(range, this.context.port)) {
      this.context.port.reveal(element, {
        block: "center",
        inline: "nearest",
      });
    }
  }

  // the text moved under the highlight
  private readonly moved = () => {
    if (this.owner.reading !== null) {
      this.schedule();
    }
  };

  start() {
    this.context.listen(window, "wheel", this.scrolled, {
      capture: true,
      passive: true,
    });

    this.context.listen(window, "touchmove", this.scrolled, {
      capture: true,
      passive: true,
    });

    this.context.listen(
      window,
      "keydown",
      (event) => {
        // in text being edited, a key moves the caret, not the view
        if (
          !typingIn(event.target) &&
          this.context.hasKeys(event) &&
          /^(Page(Up|Down)|Home|End|Arrow(Up|Down)| )$/.test(event.key)
        ) {
          this.scrolled(event);
        }
      },
      true,
    );

    this.context.listen(
      window,
      "scroll",
      () => {
        if (this.layer?.firstChild) {
          this.schedule();
        }
      },
      { capture: true, passive: true },
    );

    this.context.port.onResize(this.moved);

    this.context.listen(this.context.root, "odr-pagination-change", this.moved);

    this.context.listen(this.context.root, "odr-page-change", this.moved);
  }
}
