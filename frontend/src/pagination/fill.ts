// Adds a page and fills it, splitting a paragraph at a rendered line.

import type { TextMap } from "../odr.ts";
import { dropTail } from "./pending.ts";
import { viewportRect } from "./place.ts";
import { fragment } from "./source.ts";
import {
  type Item,
  type PageBox,
  column,
  flow,
  pending,
  root,
  templates,
  view,
} from "./state.ts";

export function page(key: string): PageBox {
  const template = templates[key] || templates.root;
  const node = template.content.firstElementChild!.cloneNode(
    true,
  ) as HTMLElement;
  if (flow.opening || flow.replacingPages > 0) {
    node.style.animation = "none";
    if (flow.replacingPages > 0) --flow.replacingPages;
  }
  node.querySelectorAll("[data-odr-marginal]").forEach((placeholder) => {
    const marginal = root.querySelector<HTMLTemplateElement>(
      `template[data-odr-marginal-template="${placeholder.getAttribute(
        "data-odr-marginal",
      )}"]`,
    );
    if (marginal) placeholder.replaceWith(marginal.content.cloneNode(true));
  });
  node
    .querySelectorAll(".odr-pagination-header, .odr-pagination-footer")
    .forEach((margin) => {
      margin.setAttribute("contenteditable", "false");
    });
  node.querySelectorAll("[id]").forEach((n) => {
    n.removeAttribute("id");
  });
  column.insertBefore(node, pending);
  flow.current = {
    node,
    body: node.querySelector<HTMLElement>(".odr-pagination-body")!,
    layout: template.getAttribute("data-odr-page-template")!,
    next: template.getAttribute("data-odr-next-layout")!,
    master: template.getAttribute("data-odr-master-page")!,
    count: 0,
    oversized: false,
    checkpoint: {
      item: flow.queue[flow.index],
      offset: flow.queue[flow.index] ? flow.queue[flow.index].offset : 0,
      pendingBreak: flow.pendingBreak,
    },
  };
  flow.pages.push(flow.current);
  pending.style.width = `${flow.current.body.offsetWidth}px`;
  return flow.current;
}

export function accept(item: Item, clone: HTMLElement, end: number) {
  item.views.push(clone);
  if (end === item.map.length) {
    dropTail(item);
  } else if (item.tail) {
    view.range(view.textMap(item.tail), 0, end - item.offset).deleteContents();
    view.bind(item.tail, item.node, end, item.map.length);
    item.tail.style.marginTop = "0";
    item.tail.style.textIndent = "0";
  }
  item.offset = end;
  ++flow.current!.count;
  item.needsPage = end < item.map.length;
}

export function fits(): boolean {
  return flow.current!.body.scrollHeight <= flow.current!.body.clientHeight + 1;
}

/// The first offset in @p map whose glyph ends below @p limit.
function firstAfter(map: TextMap, limit: number): number {
  let low = 0,
    high = map.length;
  while (low < high) {
    const middle = (low + high) >> 1;
    const rect = view.range(map, 0, middle + 1).getBoundingClientRect();
    if (rect.bottom <= limit + 0.1) low = middle + 1;
    else high = middle;
  }
  return low;
}

export function paragraph(item: Item): boolean {
  if (!item.map.length) return false;
  let start = item.offset,
    end = Math.min(item.map.length, start + 512),
    shown: HTMLElement;
  while (true) {
    shown = fragment(item, start, end);
    flow.current!.body.appendChild(shown);
    if (!fits() || end === item.map.length) break;
    shown.remove();
    end = Math.min(item.map.length, start + (end - start) * 2);
  }
  if (!fits()) {
    const map = view.textMap(shown);
    let cut = firstAfter(
      map,
      flow.current!.body.getBoundingClientRect().bottom,
    );
    if (cut < map.length) {
      // Different fonts can have different glyph bottoms on the same line.
      const overflowing = view.range(map, cut, cut + 1).getBoundingClientRect();
      cut = firstAfter(map, overflowing.top);
    }
    // A glyph can fit while its line box does not. Retain only whole lines.
    while (cut > 0) {
      const last = view.range(map, cut - 1, cut).getBoundingClientRect();
      const candidate = fragment(item, start, start + cut);
      shown.replaceWith(candidate);
      if (fits()) {
        shown = candidate;
        end = start + cut;
        break;
      }
      candidate.replaceWith(shown);
      const earlier = firstAfter(map, last.top);
      // Zero-height glyphs may offer no earlier line boundary.
      cut = earlier < cut ? earlier : 0;
    }
    if (cut === 0 || end === start) {
      shown.remove();
      if (flow.current!.count > 0) {
        item.needsPage = true;
        return true;
      }
      // Even one line, or the paragraph's fixed box, is taller than a page.
      return false;
    }
  }
  accept(item, shown, end);
  return true;
}

/// Where the text laid out so far ends, in the viewport.
export function written(): number {
  const last = flow.current!.body.lastElementChild;
  return last
    ? viewportRect(last).bottom
    : viewportRect(flow.current!.body).top;
}
