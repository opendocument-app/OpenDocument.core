// What is read, and where reading starts.

import { odr } from "../odr.ts";
import { hidden, walker } from "../search/blocks.ts";
import { atom, pending, readable, reject } from "./blocks.ts";

/// What of the window shows content.
interface Port {
  top: number;
  left: number;
  bottom: number;
  right: number;
}

/// What is read: the sheet shown, of a workbook; the source of a
/// paginated view, which holds all of the text and never changes for a
/// relayout; else the page.
export function rootOf() {
  if (odr.sheet !== undefined && odr.sheet !== null) {
    return sheetShown()!.table;
  }
  const view = odr.documentView;
  return view !== undefined && view.source ? view.source : document.body;
}

/// The sheet pinned, else the first in view, else the one `odr.sheet`
/// names: in a continuous layout every sheet shows, one under the other.
function sheetShown() {
  const sheets = odr.sheets || [];
  for (let i = 0; i < sheets.length; ++i) {
    if (sheets[i].pinned() !== null) {
      return sheets[i];
    }
  }
  for (let j = 0; j < sheets.length; ++j) {
    const rect = sheets[j].table.getBoundingClientRect();
    if (rect.height > 0 && rect.bottom > 0 && rect.top < window.innerHeight) {
      return sheets[j];
    }
  }
  return odr.sheet;
}

/// A slide, which a presentation reads one at a time. A pdf page or a
/// sheet is not in `.odr-pages`.
export function slideOf(node: Node) {
  const element =
    node.nodeType === Node.ELEMENT_NODE
      ? (node as Element)
      : node.parentElement;
  const page = element === null ? null : element.closest(".odr-page");
  return page !== null &&
    page.parentElement !== null &&
    page.parentElement.classList.contains("odr-pages") &&
    !page.parentElement.classList.contains("odr-pagination-column")
    ? page
    : null;
}

/// The node reading from the selection starts at: a sheet's pinned cell,
/// or where the selection starts, in the source of a paginated view.
export function selected(root: Element): Node | null {
  if (odr.sheet !== undefined && odr.sheet !== null) {
    const pin = sheetShown()!.pinned();
    let cell: HTMLElement | null = pin === null ? null : pin.cell;
    if (cell !== null && hidden(cell)) {
      // a header, which is not read: a row's starts at its row, a column's
      // from the view
      cell = cell.classList.contains("odr-sheet-row-header")
        ? cell.parentElement
        : null;
    }
    return cell !== null && root.contains(cell) ? cell : null;
  }
  const selection = window.getSelection();
  if (selection === null || selection.rangeCount === 0) {
    return null;
  }
  const range = selection.getRangeAt(0);
  return inSource(root, range.startContainer, range.startOffset);
}

function inSource(root: Element, node: Node, offset: number) {
  const view = odr.documentView;
  if (view !== undefined && view.active() && !view.source.contains(node)) {
    const point = view.sourceBoundary(view.sourcePoint(node, offset));
    if (point === null) {
      return null;
    }
    node = point[0];
    offset = point[1];
  }
  if (node.nodeType === Node.ELEMENT_NODE && offset < node.childNodes.length) {
    node = node.childNodes[offset];
  }
  return readable(root, node) ? node : null;
}

/// What of the window shows content. A sheet's headers stick over its cells,
/// and only a sheet is read from the column scrolled to.
function viewport(root: Element): Port {
  const corner = root.querySelector(":scope>.odr-sheet-head .odr-sheet-corner");
  if (corner === null) {
    return {
      top: 0,
      left: -Infinity,
      bottom: window.innerHeight,
      right: Infinity,
    };
  }
  const rect = corner.getBoundingClientRect();
  return {
    top: Math.max(0, rect.bottom),
    left: Math.max(0, rect.right),
    bottom: window.innerHeight,
    right: window.innerWidth,
  };
}

/// The lines of @p text that are not above the view, by their middle.
function linesFrom(text: Node, port: Port) {
  const range = document.createRange();
  range.selectNodeContents(text);
  return Array.from(range.getClientRects()).filter(
    (rect) => rect.width > 0 && (rect.top + rect.bottom) / 2 > port.top,
  );
}

function shows(rect: DOMRect, port: Port) {
  return (
    rect.top < port.bottom && rect.right > port.left && rect.left < port.right
  );
}

/// The first text in reading order that shows, or a chunk in view that has
/// not loaded; else the page shown, else the first text after the view.
export function firstInView(root: Element): Node | null {
  const view = odr.documentView;
  const paginated = view !== undefined && view.active() && view.source === root;
  const port = viewport(root);
  let following: Node | null = null;
  const walk = walker(paginated ? document.body : root, {
    reject(element) {
      if (reject(element)) {
        return true;
      }
      // asking for the text of a chunk out of view would lay it out
      if (!element.matches(".odr-chunk, .odr-pagination-chunk")) {
        return false;
      }
      const rect = element.getBoundingClientRect();
      if (rect.top >= port.bottom && following === null) {
        following = inSource(root, element, 0);
      }
      return rect.bottom <= port.top || rect.top >= port.bottom;
    },
    atom,
  });
  for (let node = walk.nextNode(); node !== null; node = walk.nextNode()) {
    const text = node.nodeType === Node.TEXT_NODE;
    if (text ? node.nodeValue!.trim() === "" : !pending(node)) {
      continue;
    }
    const lines = text ? linesFrom(node, port) : [];
    const found = text && lines.length === 0 ? null : inSource(root, node, 0);
    if (found === null) {
      continue;
    }
    if (!text || lines.some((rect) => shows(rect, port))) {
      return found;
    }
    following = following || found;
  }
  const page = document.querySelector(".odr-page-current");
  return page !== null && root.contains(page) ? page : following;
}
