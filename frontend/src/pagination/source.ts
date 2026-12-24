// The blocks of the source, and the fragments of them that a page shows.

import { type Item } from "./pagination.ts";
import { Part } from "../lifecycle.ts";
import type { Pagination } from "./pagination.ts";

export class Source extends Part<Pagination> {
  sources = new WeakMap<Node, Item>();

  private nodes(): HTMLElement[] {
    const result: HTMLElement[] = [];
    this.owner.original
      .querySelectorAll(".odr-text-flow, .odr-page-inner")
      .forEach((container) => {
        const content =
          container.querySelector(":scope > .odr-page-body") ?? container;
        content.childNodes.forEach((node) => {
          if (
            node.nodeType === 1 &&
            !(node as HTMLElement).matches(
              ".odr-page-header, .odr-page-footer, style, script, template",
            )
          ) {
            result.push(node as HTMLElement);
          }
        });
      });
    return result;
  }

  // Legacy fallback page boxes must not become paragraph boundaries in the model.
  normalizeSource() {
    if (this.owner.original.querySelector(".odr-text-flow")) {
      return;
    }
    const joined = document.createElement("div");
    joined.className = "odr-text-flow";
    this.owner.original
      .querySelectorAll(".odr-page-inner")
      .forEach((inner, group) => {
        const content = inner.querySelector(":scope > .odr-page-body") ?? inner;
        const children = Array.from(content.children).filter(
          (n) => !n.matches(".odr-page-header, .odr-page-footer"),
        );
        if (group && children.length) {
          children[0].setAttribute("data-odr-flow-break", "");
        }
        children.forEach((n) => {
          joined.appendChild(n);
        });
      });
    this.owner.original.textContent = "";
    this.owner.original.appendChild(joined);
    this.owner.flow.wasColumn = false;
    this.owner.flow.wasBackdrop = false;
  }

  /// The blocks there are now. One a list item or a cell took in is none, so
  /// `sources` drops it: a point in it belongs to the block around it.
  collect(): Item[] {
    const known = this.sources;
    this.sources = new WeakMap();
    return this.nodes().map((node) => {
      const item =
        known.get(node) ??
        ({
          node,
          offset: 0,
          views: [],
          tail: null,
        } as Partial<Item> as Item);
      this.sources.set(node, item);
      return item;
    });
  }

  fragment(item: Item, start: number, end: number): HTMLElement {
    let clone: HTMLElement;
    if (start === 0 && end === item.map.length) {
      clone = item.node.cloneNode(true) as HTMLElement;
    } else {
      const selected = this.owner.view.range(item.map, start, end);
      let contents: Node = selected.cloneContents();
      let ancestor: Node = selected.commonAncestorContainer;
      if (ancestor.nodeType === 3) {
        ancestor = ancestor.parentNode!;
      }
      while (ancestor !== item.node) {
        const wrapper = ancestor.cloneNode(false);
        wrapper.appendChild(contents);
        contents = wrapper;
        ancestor = ancestor.parentNode!;
      }
      clone = item.node.cloneNode(false) as HTMLElement;
      clone.appendChild(contents);
    }
    clone.setAttribute("data-odr-fragment", "");
    if (start > 0) {
      clone.style.marginTop = "0";
      clone.style.textIndent = "0";
    }
    if (end < item.map.length) {
      clone.style.marginBottom = "0";
    }
    return this.owner.view.bind(clone, item.node, start, end);
  }
}
