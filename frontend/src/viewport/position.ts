// Where the reader is (`reading-position.md`).

import type { TextPosition, ViewportRect } from "../../page-api";
import {
  type Leaf,
  type LeafPoint,
  eachLeaf,
  isAtom,
  isUnloaded,
  sizeOf,
  skips,
  textLength,
} from "./leaves.ts";
import { Part } from "../lifecycle.ts";
import { blocksOf } from "../source-blocks.ts";
import type { Viewport } from "./viewport.ts";

export class Position extends Part<Viewport> {
  // The blocks of the text this view shows, in order, or null in a view of
  // pages.
  textBlocks(): Element[] | null {
    const original = this.context.find(".odr-pagination-original");
    const plain = this.context.find(".odr-text-body, .odr-xml");
    return original ? blocksOf(original) : plain && [plain];
  }

  // The box of the character of @p leaf at @p offset, or of the atom it is.
  leafBox(leaf: Leaf, offset: number): ViewportRect {
    if (leaf.nodeType !== Node.TEXT_NODE) {
      return this.owner.boxes.boxOf(leaf as Element);
    }
    const range = document.createRange();
    range.setStart(leaf, offset);
    range.setEnd(leaf, Math.min((leaf as Text).length, offset + 1));
    return this.owner.boxes.boxOf(range);
  }

  // A pixel more than `topPage` allows for would skip a line of small text.
  private reaches(box: ViewportRect): boolean {
    return box.height > 0 && box.bottom > this.context.port.top + 2;
  }

  // The first leaf under @p element that reaches into the viewport, and the
  // first character of it that does.
  private topLeaf(element: Element): LeafPoint | null {
    for (let node = element.firstChild; node; node = node.nextSibling) {
      if (skips(node)) {
        continue;
      }
      const range = document.createRange();
      if (node.nodeType === Node.TEXT_NODE) {
        range.selectNodeContents(node);
        if (!this.reaches(this.owner.boxes.boxOf(range))) {
          continue;
        }
        let low = 0;
        let high = (node as Text).length - 1;
        while (low < high) {
          const middle = (low + high) >> 1;
          range.setStart(node, 0);
          range.setEnd(node, middle + 1);
          if (this.reaches(this.owner.boxes.boxOf(range))) {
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
      const box = this.owner.boxes.boxOf(node as Element);
      if (box.height > 0 && !this.reaches(box)) {
        continue;
      }
      if (isUnloaded(node) && box.height > 0) {
        const above = Math.max(0, this.context.port.top - box.top) / box.height;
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
      const found = this.topLeaf(node as Element);
      if (found !== null) {
        return found;
      }
    }
    return null;
  }

  // The elements that show the text from the top of the viewport on: the
  // blocks themselves, or under pagination what it shows of them.
  private shownBlocks(blocks: Element[]): Element[] {
    if (!this.parts.documentView?.active()) {
      return blocks;
    }
    const page = this.owner.single
      ? this.owner.pages.currentPage
      : this.owner.pages.topPage();
    const from =
      page === null
        ? this.owner.pageList.length
        : this.owner.pages.pageIndex(page);
    const shown: Element[] = [];
    for (
      let i = from;
      i < (this.owner.single ? from + 1 : this.owner.pageList.length);
      ++i
    ) {
      const content = this.owner.pageList[i].querySelector(
        ".odr-pagination-body",
      );
      shown.push(...(content === null ? [] : content.children));
    }
    this.owner
      .paginationRoot!.querySelectorAll(".odr-pagination-pending > *")
      .forEach((chunk) => {
        shown.push(...chunk.children);
      });
    return shown;
  }

  textPosition(blocks: Element[]): Required<TextPosition> {
    const shown = this.shownBlocks(blocks);
    for (const element of shown) {
      const box = this.owner.boxes.boxOf(element);
      if (
        (box.height > 0 && !this.reaches(box)) ||
        // a frame on the page, which is out of the order of the text
        /^(absolute|fixed)$/.test(getComputedStyle(element).position)
      ) {
        continue;
      }
      const top = this.topLeaf(element);
      if (top === null) {
        continue;
      }
      const mapped =
        blocks === shown ? null : this.parts.documentView!.mapping(element);
      const source = mapped ? mapped.source : element;
      let text = (mapped ? mapped.start : 0) + top.offset;
      eachLeaf(element, (leaf) => {
        if (leaf !== top.leaf) {
          text += sizeOf(leaf);
        }
        return leaf === top.leaf;
      });
      for (let j = 0; j < blocks.length && blocks[j] !== source; ++j) {
        text += textLength(blocks[j]);
      }
      if (isUnloaded(top.leaf)) {
        return { text, y: 0 };
      }
      const line = this.leafBox(top.leaf, top.offset);
      return {
        text,
        y: line.height
          ? (this.owner.pages.shownTop() - line.top) / line.height
          : 0,
      };
    }
    // below all of it
    const length = blocks.reduce((sum, block) => sum + textLength(block), 0);
    return { text: length, y: 0 };
  }

  // The box a place on @p page is a fraction of. That of a sheet is its rows,
  // as the empty grid around them grows with the view.
  placeBox(
    page: Element,
  ): Pick<ViewportRect, "left" | "top" | "width" | "height"> {
    const rows = page.querySelectorAll(".odr-sheet-rows");
    if (rows.length === 0) {
      return this.owner.boxes.boxOf(page);
    }
    const first = this.owner.boxes.boxOf(rows[0]);
    return {
      left: first.left,
      top: first.top,
      width: first.width,
      height: this.owner.boxes.boxOf(rows[rows.length - 1]).bottom - first.top,
    };
  }

  offer() {
    // Where the reader is, for `setPosition` in this or another render of the
    // same file. `{text, y}` in a text, `{page, x, y}` in a view of pages.
    this.api.getPosition = () => {
      if (this.owner.seeker.seeking !== null) {
        return { ...this.owner.seeker.seeking.position };
      }
      const blocks = this.textBlocks();
      if (blocks !== null) {
        return this.textPosition(blocks);
      }
      let page = this.owner.single
        ? this.owner.pages.currentPage
        : (this.owner.turns.heldPage() ?? this.owner.pages.topPage());
      if (page === null && this.owner.pageList.length > 0) {
        page = this.owner.pageList[this.owner.pageList.length - 1];
      }
      const box = this.placeBox(page ?? this.owner.body);
      return {
        page: page === null ? 0 : this.owner.pages.pageIndex(page),
        x: box.width ? (this.context.port.left - box.left) / box.width : 0,
        y: box.height
          ? (this.owner.pages.shownTop() - box.top) / box.height
          : 0,
      };
    };
  }
}
