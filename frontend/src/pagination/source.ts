// The blocks of the source, and the fragments of them that a page shows.

import { type Item, flow, original, view } from "./state.ts";

function nodes(): HTMLElement[] {
  const result: HTMLElement[] = [];
  original
    .querySelectorAll(".odr-text-flow, .odr-page-inner")
    .forEach((container) => {
      const content =
        container.querySelector(":scope > .odr-page-body") || container;
      content.childNodes.forEach((node) => {
        if (
          node.nodeType === 1 &&
          !(node as HTMLElement).matches(
            ".odr-page-header, .odr-page-footer, style, script, template",
          )
        )
          result.push(node as HTMLElement);
      });
    });
  return result;
}

// Legacy fallback page boxes must not become paragraph boundaries in the model.
export function normalizeSource() {
  if (original.querySelector(".odr-text-flow")) return;
  const joined = document.createElement("div");
  joined.className = "odr-text-flow";
  original.querySelectorAll(".odr-page-inner").forEach((inner, group) => {
    const content = inner.querySelector(":scope > .odr-page-body") || inner;
    const children = Array.from(content.children).filter(
      (n) => !n.matches(".odr-page-header, .odr-page-footer"),
    );
    if (group && children.length)
      children[0].setAttribute("data-odr-flow-break", "");
    children.forEach((n) => {
      joined.appendChild(n);
    });
  });
  original.textContent = "";
  original.appendChild(joined);
  flow.wasColumn = false;
  flow.wasBackdrop = false;
}

export let sources = new WeakMap<Node, Item>();

/// The blocks there are now. One a list item or a cell took in is none, so
/// `sources` drops it: a point in it belongs to the block around it.
export function collect(): Item[] {
  const known = sources;
  sources = new WeakMap();
  return nodes().map((node) => {
    const item =
      known.get(node) ||
      ({
        node,
        offset: 0,
        views: [],
        tail: null,
      } as Partial<Item> as Item);
    sources.set(node, item);
    return item;
  });
}

export function fragment(item: Item, start: number, end: number): HTMLElement {
  let clone: HTMLElement;
  if (start === 0 && end === item.map.length)
    clone = item.node.cloneNode(true) as HTMLElement;
  else {
    let selected = view.range(item.map, start, end),
      contents: Node = selected.cloneContents();
    let ancestor: Node = selected.commonAncestorContainer;
    if (ancestor.nodeType === 3) ancestor = ancestor.parentNode!;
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
  if (end < item.map.length) clone.style.marginBottom = "0";
  return view.bind(clone, item.node, start, end);
}
