// What is read, and where reading starts.

import { hidden, walker } from "../search/blocks.ts";
import { atom, pending, readable, reject } from "./blocks.ts";
import { Part } from "../lifecycle.ts";
import type { Port } from "../port.ts";
import type { ReadAloud } from "./read-aloud.ts";

/// What of the port shows content.
interface Shown {
  top: number;
  left: number;
  bottom: number;
  right: number;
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

/// What of the port shows content. A sheet's headers stick over its cells,
/// and only a sheet is read from the column scrolled to.
function shownOf(root: Element, port: Port): Shown {
  const corner = root.querySelector(":scope>.odr-sheet-head .odr-sheet-corner");
  if (corner === null) {
    return {
      top: port.top,
      left: -Infinity,
      bottom: port.bottom,
      right: Infinity,
    };
  }
  const rect = corner.getBoundingClientRect();
  return {
    top: Math.max(port.top, rect.bottom),
    left: Math.max(port.left, rect.right),
    bottom: port.bottom,
    right: port.right,
  };
}

/// The lines of @p text that are not above the view, by their middle.
function linesFrom(text: Node, port: Shown) {
  const range = document.createRange();
  range.selectNodeContents(text);
  return Array.from(range.getClientRects()).filter(
    (rect) => rect.width > 0 && (rect.top + rect.bottom) / 2 > port.top,
  );
}

function shows(rect: DOMRect, port: Shown) {
  return (
    rect.top < port.bottom && rect.right > port.left && rect.left < port.right
  );
}

export class Place extends Part<ReadAloud> {
  /// What is read: the sheet shown, of a workbook; the source of a
  /// paginated view, which holds all of the text and never changes for a
  /// relayout; else the page.
  rootOf() {
    const sheet = this.sheetShown();
    if (sheet !== null) {
      return sheet.table;
    }
    const view = this.parts.documentView;
    return view !== undefined && view.source ? view.source : this.context.root;
  }

  /// The sheet pinned, else the first in view, else the one `odr.sheet`
  /// names: in a continuous layout every sheet shows, one under the other.
  private sheetShown() {
    if (this.parts.sheets === undefined) {
      return null;
    }
    const sheets = this.parts.sheets.all;
    for (let i = 0; i < sheets.length; ++i) {
      if (sheets[i].pinned() !== null) {
        return sheets[i];
      }
    }
    const port = this.context.port;
    for (let j = 0; j < sheets.length; ++j) {
      const rect = sheets[j].table.getBoundingClientRect();
      if (rect.height > 0 && rect.bottom > port.top && rect.top < port.bottom) {
        return sheets[j];
      }
    }
    return this.parts.sheets.current();
  }

  /// The node reading from the selection starts at: a sheet's pinned cell,
  /// or where the selection starts, in the source of a paginated view.
  selected(root: Element): Node | null {
    const sheet = this.sheetShown();
    if (sheet !== null) {
      const pin = sheet.pinned();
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
    const selection = this.context.selection();
    if (selection === null || selection.rangeCount === 0) {
      return null;
    }
    const range = selection.getRangeAt(0);
    return this.inSource(root, range.startContainer, range.startOffset);
  }

  private inSource(root: Element, node: Node, offset: number) {
    const view = this.parts.documentView;
    if (view !== undefined && view.active() && !view.source.contains(node)) {
      const point = view.sourceBoundary(view.sourcePoint(node, offset));
      if (point === null) {
        return null;
      }
      node = point[0];
      offset = point[1];
    }
    if (
      node.nodeType === Node.ELEMENT_NODE &&
      offset < node.childNodes.length
    ) {
      node = node.childNodes[offset];
    }
    return readable(root, node) ? node : null;
  }

  /// The first text in reading order that shows, or a chunk in view that has
  /// not loaded; else the page shown, else the first text after the view.
  firstInView(root: Element): Node | null {
    const view = this.parts.documentView;
    const paginated =
      view !== undefined && view.active() && view.source === root;
    const port = shownOf(root, this.context.port);
    let following: Node | null = null;
    const walk = walker(paginated ? this.context.root : root, {
      reject: (element) => {
        if (reject(element)) {
          return true;
        }
        // asking for the text of a chunk out of view would lay it out
        if (!element.matches(".odr-chunk, .odr-pagination-chunk")) {
          return false;
        }
        const rect = element.getBoundingClientRect();
        if (rect.top >= port.bottom && following === null) {
          following = this.inSource(root, element, 0);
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
      const found =
        text && lines.length === 0 ? null : this.inSource(root, node, 0);
      if (found === null) {
        continue;
      }
      if (!text || lines.some((rect) => shows(rect, port))) {
        return found;
      }
      following = following || found;
    }
    const page = this.context.find(".odr-page-current");
    return page !== null && root.contains(page) ? page : following;
  }
}
