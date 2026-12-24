// Where the voice is, drawn over the page and kept in view.

import type { Boundary } from "../odr.ts";
import type { PartPiece, Spoken } from "./parts.ts";
import { Part } from "../lifecycle.ts";
import type { Stop } from "../lifecycle.ts";
import type { Port } from "../port.ts";
import type { ReadAloud } from "./read-aloud.ts";

interface PlacedRect {
  rect: DOMRect;
  outline: boolean;
}

// the reader's own scroll wins over following the voice for this long
const SCROLLED_AWAY = 5000;

function cellOf(utterance: Spoken) {
  const owner = utterance.block.owners[0];
  return owner !== null && owner.closest(".odr-sheet") !== null
    ? owner.closest("td")
    : null;
}

function paint(name: string, ranges: Range[]) {
  if (ranges.length === 0) {
    CSS.highlights.delete(name);
    return;
  }
  const highlight = new Highlight();
  ranges.forEach((range) => {
    highlight.add(range);
  });
  CSS.highlights.set(name, highlight);
}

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
  private readonly boxes: HTMLElement[] = [];
  private frame: Stop | null = null;
  private styled = false;
  private scrolledAt = -Infinity;

  /// Where the pages a paginated view projects show a point of its source,
  /// null where they do not yet.
  private shown(node: Node, offset: number): Boundary | null {
    const view = this.parts.documentView;
    if (view === undefined || !view.active() || !view.source.contains(node)) {
      return [node, offset];
    }
    const point = view.sourcePoint(node, offset);
    return point === null ? null : view.viewPoint(point);
  }

  private edge(piece: PartPiece, at: number) {
    const node = piece.node!;
    if (node.nodeType === Node.TEXT_NODE) {
      return this.shown(node, piece.offset + at - piece.begin);
    }
    const parent = node.parentNode!;
    const index = Array.prototype.indexOf.call(parent.childNodes, node);
    return this.shown(parent, at > piece.begin ? index + 1 : index);
  }

  /// The DOM ranges `[begin, end)` of @p utterance covers, as shown: one
  /// for each node it came from, so what lies between, a list's marker or
  /// the space between two lines, is not painted.
  rangesOf(utterance: Spoken, begin: number, end: number) {
    const ranges: Range[] = [];
    utterance.pieces.forEach((piece) => {
      if (
        piece.node === null ||
        !piece.node.isConnected ||
        piece.end <= begin ||
        piece.begin >= end
      ) {
        return;
      }
      const start = this.edge(piece, Math.max(begin, piece.begin));
      const stop = this.edge(piece, Math.min(end, piece.end));
      if (start === null || stop === null) {
        return;
      }
      const range = document.createRange();
      try {
        range.setStart(start[0], start[1]);
        range.setEnd(stop[0], stop[1]);
      } catch (error) {
        // an edit took the offset away
        return;
      }
      ranges.push(range);
    });
    return ranges;
  }

  /// The page's highlights are of all its documents.
  private nameOf(key: string) {
    return this.context.whole
      ? `odr-read-${key}`
      : `odr-read-${this.context.id}-${key}`;
  }

  private ensureStyle() {
    if (this.styled) {
      return;
    }
    this.styled = true;
    const style = document.createElement("style");
    style.textContent =
      `::highlight(${this.nameOf("block")}){background-color:rgba(255,213,0,.25)}` +
      `::highlight(${this.nameOf("word")}){background-color:rgba(255,170,0,.55)}` +
      ".odr-read-box{position:absolute;left:0;top:0;box-sizing:border-box;border-radius:2px}";
    document.head.appendChild(style);
    this.context.own(() => style.remove());
  }

  private ensureLayer() {
    if (this.layer !== null) {
      return;
    }
    // past `<body>`, the editable root, and fixed, so a scroll only moves
    // what is placed in it
    this.layer = document.createElement("div");
    this.layer.className = "odr-read-layer";
    this.layer.setAttribute("aria-hidden", "true");
    this.layer.style.cssText =
      "position:fixed;inset:0;pointer-events:none;overflow:hidden;z-index:2147483645";
    document.documentElement.appendChild(this.layer);
    this.context.own(() => this.layer!.remove());
  }

  /// Boxes over @p rects: a sheet's cell, outlined as a selection is, and
  /// the block where the browser paints no highlight.
  private place(rects: PlacedRect[]) {
    this.context.port.clip(this.layer!);
    let used = 0;
    rects.forEach((given) => {
      const rect = given.rect;
      if (rect.width === 0 && rect.height === 0) {
        return;
      }
      let box = this.boxes[used];
      if (box === undefined) {
        box = document.createElement("div");
        box.className = "odr-read-box";
        this.layer!.appendChild(box);
        this.boxes.push(box);
      }
      box.style.border = given.outline ? "2px solid rgb(255,170,0)" : "none";
      // important, as `document-dark.css` clears the background of every `div`
      box.style.setProperty(
        "background",
        given.outline ? "none" : "rgba(255,213,0,.25)",
        "important",
      );
      box.style.width = `${rect.width}px`;
      box.style.height = `${rect.height}px`;
      box.style.transform = `translate(${rect.left}px,${rect.top}px)`;
      box.style.display = "";
      ++used;
    });
    for (let i = used; i < this.boxes.length; ++i) {
      this.boxes[i].style.display = "none";
    }
  }

  private readonly draw = () => {
    this.frame = null;
    this.ensureStyle();
    const utterance =
      this.owner.state === null ? null : this.owner.state.current;
    const block =
      utterance === null
        ? []
        : this.rangesOf(utterance, 0, utterance.text.length);
    const word =
      utterance === null || utterance.stale || utterance.word === null
        ? []
        : this.rangesOf(utterance, utterance.word[0], utterance.word[1]);
    if (this.tints) {
      paint(this.nameOf("block"), block);
      paint(this.nameOf("word"), word);
    }
    const rects: PlacedRect[] = [];
    const cell = utterance === null ? null : cellOf(utterance);
    if (cell !== null) {
      rects.push({ rect: cell.getBoundingClientRect(), outline: true });
    }
    if (!this.tints) {
      block.forEach((range) => {
        Array.from(range.getClientRects()).forEach((rect) => {
          rects.push({ rect, outline: false });
        });
      });
    }
    if (rects.length > 0 || this.layer !== null) {
      this.ensureLayer();
      this.place(rects);
    }
  };

  schedule() {
    if (this.frame === null) {
      this.frame = this.context.frame(this.draw);
    }
  }

  clear() {
    if (this.frame !== null) {
      this.frame();
      this.frame = null;
    }
    if (this.tints) {
      CSS.highlights.delete(this.nameOf("block"));
      CSS.highlights.delete(this.nameOf("word"));
    }
    if (this.layer !== null) {
      this.place([]);
    }
  }

  private readonly scrolled = (event: Event) => {
    if (this.context.reaches(event.target)) {
      this.scrolledAt = Date.now();
    }
  };

  /// Brings the first of @p ranges into view, turning to its page, unless
  /// the reader scrolled away a moment ago. One in view stays where it is.
  follow(ranges: Range[]) {
    const range = ranges.length === 0 ? null : ranges[0];
    if (range === null || Date.now() - this.scrolledAt < SCROLLED_AWAY) {
      return;
    }
    if (inView(range, this.context.port)) {
      return;
    }
    const node = range.startContainer;
    let element: Node | null =
      node.nodeType === Node.ELEMENT_NODE
        ? node.childNodes[range.startOffset] || node
        : node;
    if (element.nodeType !== Node.ELEMENT_NODE) {
      element = element.parentElement;
    }
    if (element === null) {
      return;
    }
    // a page a single-page layout hides, or a chunk not laid out
    if (this.parts.chunks !== undefined) {
      this.parts.chunks.show(element as Element);
    }
    if (!inView(range, this.context.port)) {
      this.context.port.reveal(element as Element, {
        block: "center",
        inline: "nearest",
      });
    }
  }

  // the text moved under the highlight
  private readonly moved = () => {
    if (this.owner.state !== null) {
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
        const target = event.target as HTMLElement | null;
        const editing =
          target !== null &&
          target.nodeType === Node.ELEMENT_NODE &&
          (target.isContentEditable ||
            /^(INPUT|TEXTAREA|SELECT)$/.test(target.nodeName));
        if (
          !editing &&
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
        if (this.boxes.length > 0) {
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
