// Where the voice is, drawn over the page and kept in view.

import { odr } from "../odr.ts";
import type { Boundary } from "../odr.ts";
import type { Part, PartPiece } from "./parts.ts";
import { state } from "./reading.ts";

interface PlacedRect {
  rect: DOMRect;
  outline: boolean;
}

// the reader's own scroll wins over following the voice for this long
const SCROLLED_AWAY = 5000;

/// Where the pages a paginated view projects show a point of its source,
/// null where they do not yet.
function shown(node: Node, offset: number): Boundary | null {
  const view = odr.documentView;
  if (view === undefined || !view.active() || !view.source.contains(node)) {
    return [node, offset];
  }
  const point = view.sourcePoint(node, offset);
  return point === null ? null : view.viewPoint(point);
}

function edge(piece: PartPiece, at: number) {
  const node = piece.node!;
  if (node.nodeType === Node.TEXT_NODE) {
    return shown(node, piece.offset + at - piece.begin);
  }
  const parent = node.parentNode!;
  const index = Array.prototype.indexOf.call(parent.childNodes, node);
  return shown(parent, at > piece.begin ? index + 1 : index);
}

/// The DOM ranges `[begin, end)` of @p utterance covers, as shown: one
/// for each node it came from, so what lies between, a list's marker or
/// the space between two lines, is not painted.
export function rangesOf(utterance: Part, begin: number, end: number) {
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
    const start = edge(piece, Math.max(begin, piece.begin));
    const stop = edge(piece, Math.min(end, piece.end));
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

function cellOf(utterance: Part) {
  const owner = utterance.block.owners[0];
  return owner !== null && owner.closest(".odr-sheet") !== null
    ? owner.closest("td")
    : null;
}

const tints =
  typeof CSS !== "undefined" &&
  CSS.highlights !== undefined &&
  typeof Highlight === "function";
let layer: HTMLElement | null = null;
const boxes: HTMLElement[] = [];
let frame = 0;

let styled = false;

function ensureStyle() {
  if (styled) {
    return;
  }
  styled = true;
  const style = document.createElement("style");
  style.textContent =
    "::highlight(odr-read-block){background-color:rgba(255,213,0,.25)}" +
    "::highlight(odr-read-word){background-color:rgba(255,170,0,.55)}" +
    ".odr-read-box{position:absolute;left:0;top:0;box-sizing:border-box;border-radius:2px}";
  document.head.appendChild(style);
}

function ensureLayer() {
  if (layer !== null) {
    return;
  }
  // past `<body>`, the editable root, and fixed, so a scroll only moves
  // what is placed in it
  layer = document.createElement("div");
  layer.className = "odr-read-layer";
  layer.setAttribute("aria-hidden", "true");
  layer.style.cssText =
    "position:fixed;inset:0;pointer-events:none;overflow:hidden;z-index:2147483645";
  document.documentElement.appendChild(layer);
}

/// Boxes over @p rects: a sheet's cell, outlined as a selection is, and
/// the block where the browser paints no highlight.
function place(rects: PlacedRect[]) {
  let used = 0;
  rects.forEach((given) => {
    const rect = given.rect;
    if (rect.width === 0 && rect.height === 0) {
      return;
    }
    let box = boxes[used];
    if (box === undefined) {
      box = document.createElement("div");
      box.className = "odr-read-box";
      layer!.appendChild(box);
      boxes.push(box);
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
  for (let i = used; i < boxes.length; ++i) {
    boxes[i].style.display = "none";
  }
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

function draw() {
  frame = 0;
  ensureStyle();
  const utterance = state === null ? null : state.current;
  const block =
    utterance === null ? [] : rangesOf(utterance, 0, utterance.text.length);
  const word =
    utterance === null || utterance.stale || utterance.word === null
      ? []
      : rangesOf(utterance, utterance.word[0], utterance.word[1]);
  if (tints) {
    paint("odr-read-block", block);
    paint("odr-read-word", word);
  }
  const rects: PlacedRect[] = [];
  const cell = utterance === null ? null : cellOf(utterance);
  if (cell !== null) {
    rects.push({ rect: cell.getBoundingClientRect(), outline: true });
  }
  if (!tints) {
    block.forEach((range) => {
      Array.from(range.getClientRects()).forEach((rect) => {
        rects.push({ rect, outline: false });
      });
    });
  }
  if (rects.length > 0 || layer !== null) {
    ensureLayer();
    place(rects);
  }
}

export function schedule() {
  if (frame === 0) {
    frame = requestAnimationFrame(draw);
  }
}

export function clear() {
  if (frame !== 0) {
    cancelAnimationFrame(frame);
  }
  frame = 0;
  if (tints) {
    CSS.highlights.delete("odr-read-block");
    CSS.highlights.delete("odr-read-word");
  }
  if (layer !== null) {
    place([]);
  }
}

let scrolledAt = -Infinity;
function scrolled() {
  scrolledAt = Date.now();
}
window.addEventListener("wheel", scrolled, { capture: true, passive: true });
window.addEventListener("touchmove", scrolled, {
  capture: true,
  passive: true,
});
window.addEventListener(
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
      /^(Page(Up|Down)|Home|End|Arrow(Up|Down)| )$/.test(event.key)
    ) {
      scrolled();
    }
  },
  true,
);

function inView(range: Range) {
  const rects = range.getClientRects();
  if (rects.length === 0) {
    return false;
  }
  const rect = rects[0];
  return (
    (rect.width > 0 || rect.height > 0) &&
    rect.top >= 0 &&
    rect.bottom <= window.innerHeight &&
    rect.left >= 0 &&
    rect.right <= window.innerWidth
  );
}

/// Brings the first of @p ranges into view, turning to its page, unless
/// the reader scrolled away a moment ago. One in view stays where it is.
export function follow(ranges: Range[]) {
  const range = ranges.length === 0 ? null : ranges[0];
  if (range === null || Date.now() - scrolledAt < SCROLLED_AWAY) {
    return;
  }
  if (inView(range)) {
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
  if (odr.chunks !== undefined && typeof odr.chunks.show === "function") {
    odr.chunks.show(element as Element);
  }
  if (!inView(range)) {
    (element as Element).scrollIntoView({ block: "center", inline: "nearest" });
  }
}

window.addEventListener(
  "scroll",
  () => {
    if (boxes.length > 0) {
      schedule();
    }
  },
  { capture: true, passive: true },
);
// the text moved under the highlight
function moved() {
  if (state !== null) {
    schedule();
  }
}
window.addEventListener("resize", moved);
document.addEventListener("odr-pagination-change", moved);
document.addEventListener("odr-page-change", moved);
