// Where the reader is (`reading-position.md`).

import type { TextPosition, ViewportRect } from "../../page-api";
import { odr } from "../odr.ts";
import { boxOf } from "./boxes.ts";
import { body, pageList, paginationRoot, single } from "./dom.ts";
import {
  type Leaf,
  type LeafPoint,
  eachLeaf,
  isAtom,
  isUnloaded,
  sizeOf,
  skips,
  textBlocks,
  textLength,
} from "./leaves.ts";
import { aloneAbove, currentPage, pageIndex, topPage } from "./pages.ts";
import { seeking } from "./seek.ts";
import { readPage } from "./turns.ts";

// A pixel more than `topPage` allows for would skip a line of small text.
function reaches(box: ViewportRect): boolean {
  return box.height > 0 && box.bottom > 2;
}

// The box of the character of @p leaf at @p offset, or of the atom it is.
export function leafBox(leaf: Leaf, offset: number): ViewportRect {
  if (leaf.nodeType !== Node.TEXT_NODE) {
    return boxOf(leaf as Element);
  }
  const range = document.createRange();
  range.setStart(leaf, offset);
  range.setEnd(leaf, Math.min((leaf as Text).length, offset + 1));
  return boxOf(range);
}

// The first leaf under @p element that reaches into the viewport, and the
// first character of it that does.
function topLeaf(element: Element): LeafPoint | null {
  for (let node = element.firstChild; node; node = node.nextSibling) {
    if (skips(node)) {
      continue;
    }
    const range = document.createRange();
    if (node.nodeType === Node.TEXT_NODE) {
      range.selectNodeContents(node);
      if (!reaches(boxOf(range))) {
        continue;
      }
      let low = 0;
      let high = (node as Text).length - 1;
      while (low < high) {
        const middle = (low + high) >> 1;
        range.setStart(node, 0);
        range.setEnd(node, middle + 1);
        if (reaches(boxOf(range))) {
          high = middle;
        } else {
          low = middle + 1;
        }
      }
      return { leaf: node as Text, offset: low };
    }
    if (node.nodeType !== Node.ELEMENT_NODE) {
      continue;
    }
    const box = boxOf(node as Element);
    if (box.height > 0 && !reaches(box)) {
      continue;
    }
    if (isUnloaded(node) && box.height > 0) {
      const above = Math.max(0, -box.top) / box.height;
      return {
        leaf: node as Element,
        offset: Math.floor(above * sizeOf(node as Element)),
      };
    }
    if (isAtom(node)) {
      if (box.height > 0) {
        return { leaf: node as Element, offset: 0 };
      }
      continue;
    }
    const found = topLeaf(node as Element);
    if (found !== null) {
      return found;
    }
  }
  return null;
}

// The elements that show the text from the top of the viewport on: the
// blocks themselves, or under pagination what it shows of them.
function shownBlocks(blocks: Element[]): Element[] {
  if (!odr.documentView || !odr.documentView.active()) {
    return blocks;
  }
  const page = single ? currentPage : topPage();
  const from = page === null ? pageList.length : pageIndex(page);
  const shown: Element[] = [];
  for (let i = from; i < (single ? from + 1 : pageList.length); ++i) {
    const content = pageList[i].querySelector(".odr-pagination-body");
    shown.push(...(content === null ? [] : content.children));
  }
  paginationRoot!
    .querySelectorAll(".odr-pagination-pending > *")
    .forEach((chunk) => {
      shown.push(...chunk.children);
    });
  return shown;
}

export function textPosition(blocks: Element[]): Required<TextPosition> {
  const shown = shownBlocks(blocks);
  for (let i = 0; i < shown.length; ++i) {
    const box = boxOf(shown[i]);
    if (
      (box.height > 0 && !reaches(box)) ||
      // a frame on the page, which is out of the order of the text
      /^(absolute|fixed)$/.test(getComputedStyle(shown[i]).position)
    ) {
      continue;
    }
    const top = topLeaf(shown[i]);
    if (top === null) {
      continue;
    }
    const mapped =
      blocks === shown ? null : odr.documentView!.mapping(shown[i]);
    const source = mapped ? mapped.source : shown[i];
    let text = (mapped ? mapped.start : 0) + top.offset;
    eachLeaf(shown[i], (leaf) => {
      if (leaf === top.leaf) {
        return true;
      }
      text += sizeOf(leaf);
    });
    for (let j = 0; j < blocks.length && blocks[j] !== source; ++j) {
      text += textLength(blocks[j]);
    }
    if (isUnloaded(top.leaf)) {
      return { text, y: 0 };
    }
    const line = leafBox(top.leaf, top.offset);
    return {
      text,
      y: line.height ? (aloneAbove() - line.top) / line.height : 0,
    };
  }
  // below all of it
  const length = blocks.reduce((sum, block) => sum + textLength(block), 0);
  return { text: length, y: 0 };
}

// The box a place on @p page is a fraction of. That of a sheet is its rows,
// as the empty grid around them grows with the view.
export function placeBox(
  page: Element,
): Pick<ViewportRect, "left" | "top" | "width" | "height"> {
  const rows = page.querySelectorAll(".odr-sheet-rows");
  if (rows.length === 0) {
    return boxOf(page);
  }
  const first = boxOf(rows[0]);
  return {
    left: first.left,
    top: first.top,
    width: first.width,
    height: boxOf(rows[rows.length - 1]).bottom - first.top,
  };
}

// Where the reader is, for `setPosition` in this or another render of the
// same file. `{text, y}` in a text, `{page, x, y}` in a view of pages.
odr.getPosition = function () {
  if (seeking !== null) {
    return Object.assign({}, seeking.position);
  }
  const blocks = textBlocks();
  if (blocks !== null) {
    return textPosition(blocks);
  }
  let page = single ? currentPage : readPage();
  if (page === null && pageList.length > 0) {
    page = pageList[pageList.length - 1];
  }
  const box = placeBox(page || body);
  return {
    page: page === null ? 0 : pageIndex(page),
    x: box.width ? -box.left / box.width : 0,
    y: box.height ? (aloneAbove() - box.top) / box.height : 0,
  };
};
