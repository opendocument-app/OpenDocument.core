// The passes over the text: starting, going on near the viewport, waiting and
// ending.

import { accept, fits, page, paragraph, written } from "./fill.ts";
import { dropTail, tail } from "./pending.ts";
import { readingPosition, viewportRect } from "./place.ts";
import { collect, fragment, normalizeSource, sources } from "./source.ts";
import {
  type Item,
  type PageBox,
  column,
  flow,
  options,
  original,
  pending,
  report,
  revealing,
  root,
  single,
  templates,
  view,
} from "./state.ts";

let frame = 0;
let timer = 0;
let started = false;
export let restartPending = false;

// What keeps the source shown.
export const suspended = { searching: false, printing: false };

// Under `single`, the page shown and one asked for past those laid out,
// which `viewport.js` states.
let shownPage = 0;
let wantedPage = -1;

// The block and the offset in it a reading position asked for.
let wantedText: { item: Item; offset: number } | null = null;

// WAI-ARIA's "still being updated": set while layout work is queued, so a
// reader or a screenshot can wait for the pages to settle.
export function busy() {
  if (frame || timer || restartPending) {
    root.setAttribute("aria-busy", "true");
  } else {
    root.removeAttribute("aria-busy");
  }
}

export function restartLater(delay: number) {
  clearTimeout(timer);
  timer = setTimeout(() => {
    timer = 0;
    layOut();
  }, delay);
  busy();
}

export function pause() {
  cancelAnimationFrame(frame);
  frame = 0;
  clearTimeout(timer);
  timer = 0;
  busy();
}

export function invalidate() {
  if (flow.active) restartLater(100);
}

/// Says that what shows the text is about to change, for `viewport.js` to
/// hold the reader's place over it.
export function leaving() {
  document.body.dispatchEvent(
    new CustomEvent("odr-pagination-leave", { bubbles: true }),
  );
}

export function stop() {
  if (!flow.active) return;
  leaving();
  if (view.finishComposition) view.finishComposition();
  pause();
  const selection = view.capture();
  flow.active = false;
  flow.pages.forEach((p) => {
    p.node.remove();
  });
  flow.pages = [];
  flow.current = null;
  flow.oversized = 0;
  pending.textContent = "";
  column.style.removeProperty("min-height");
  flow.queue.forEach((item) => {
    item.views = [];
    item.tail = null;
  });
  original.hidden = false;
  original.removeAttribute("contenteditable");
  original.removeAttribute("aria-hidden");
  original.querySelectorAll("[data-odr-source-bookmark]").forEach((n) => {
    n.id = n.getAttribute("data-odr-source-bookmark")!;
    n.removeAttribute("data-odr-source-bookmark");
  });
  root.classList.remove("odr-pagination-active");
  root.classList.toggle("odr-pages", flow.wasColumn);
  document.body.classList.toggle("odr-background", flow.wasBackdrop);
  view.discardRecords();
  view.restore(selection);
}

export function decorations() {
  root.classList.toggle("odr-pagination-borders", options.showPageBorders);
  root.classList.toggle("odr-pagination-animate", options.animate);
  if (flow.active)
    document.body.classList.toggle("odr-background", options.showPageBorders);
}

export const layOut = revealing(() => {
  const first = !started;
  started = true;
  if (view.isComposing()) {
    restartPending = true;
    busy();
    return;
  }
  if (!first && !flow.active) leaving();
  restartPending = false;
  const selection = view.capture();
  // a relayout replaces pages already seen, which fade in only once
  const shown = flow.pages.length;
  stop();
  if (!options.enabled || suspended.printing || suspended.searching) {
    report();
    return;
  }
  normalizeSource();
  original.querySelectorAll("[id]").forEach((n) => {
    n.setAttribute("data-odr-source-bookmark", n.id);
    n.removeAttribute("id");
  });
  flow.queue = collect();
  flow.index = 0;
  flow.pendingBreak = false;
  flow.restartKey = "root";
  flow.replacingPages = shown;
  flow.queue.forEach((item) => {
    item.map = view.textMap(item.node);
    item.text = item.node.textContent;
    item.offset = 0;
    item.views = [];
    item.needsPage = false;
    item.after = undefined;
    tail(item, 0);
  });
  flow.active = true;
  original.hidden = true;
  original.setAttribute("contenteditable", "false");
  original.setAttribute("aria-hidden", "true");
  root.classList.remove("odr-pages");
  root.classList.add("odr-pagination-active");
  decorations();
  view.discardRecords();
  view.restore(selection);
  schedule();
  report();
});

/// Starts, unless a host did already.
export function open() {
  if (!started) layOut();
}

function force(value: string): boolean {
  return /^(page|always|left|right|recto|verso)$/.test(value);
}

function near(): boolean {
  if (flow.current === null) return true;
  // the page to turn to next is there
  if (single && flow.pages.length <= Math.max(shownPage, wantedPage) + 2)
    return true;
  if (flow.pages.length <= wantedPage + 1) return true;
  if (wantedText && !laidOut(wantedText.item, wantedText.offset)) return true;
  if (single) return false;
  return viewportRect(flow.current.node).bottom < window.innerHeight * 3;
}

function laidOut(item: Item, offset: number): boolean {
  const at = flow.queue.indexOf(item);
  return at < flow.index || (at === flow.index && offset < item.offset);
}

/// What shows the text at @p offset of the block @p element. Null where it
/// is not laid out yet, which this asks for; null as @p element ends that.
export function reach(
  element: Element | null,
  offset?: number,
): HTMLElement | null {
  const item = element && sources.get(element);
  wantedText = null;
  if (!flow.active || !item) return null;
  if (!laidOut(item, offset!)) {
    wantedText = { item, offset: offset! };
    schedule();
    return null;
  }
  return (
    item.views.find((shown) => view.mapping(shown)!.end > offset!) ||
    item.views[item.views.length - 1] ||
    null
  );
}

export function showPage(index: number | null) {
  if (!single) return;
  if (index !== null) shownPage = index;
  schedule();
}

export function wantPage(index: number) {
  wantedPage = index;
  schedule();
}

export function schedule() {
  if (
    !flow.active ||
    frame ||
    view.isComposing() ||
    (flow.current !== null && flow.index === flow.queue.length)
  )
    return;
  frame = requestAnimationFrame(() => {
    step();
    busy();
  });
  busy();
}

/// Lays out for a frame's budget, and whatever that takes up to @p required,
/// however far from the viewport.
export const step = revealing(
  (restorePosition?: (() => void) | null, required?: Item | null) => {
    frame = 0;
    function short(): boolean {
      return !!required && flow.queue.indexOf(required) >= flow.index;
    }
    if (!flow.active || view.isComposing() || !(near() || short())) return;
    const selection = view.capture();
    // Without an edit, a step only adds pages at the frontier: text above it
    // stays put, and pending text below it has no anchor.
    restorePosition = restorePosition || readingPosition(false);
    const deadline =
      performance.now() + (wantedText || (!single && wantedPage >= 0) ? 40 : 6);
    // A page keeps its height until it is oversized, so only a new or grown
    // page can carry the frontier away; scroll anchoring moves pages only while
    // the frontier is above the viewport, where it stays near either way.
    let measured: PageBox | null = null,
      wasNear = true;
    function stillNear(): boolean {
      if (flow.current !== measured || flow.current!.oversized) {
        measured = flow.current;
        wasNear = near();
      }
      return wasNear;
    }
    if (flow.current === null) flow.current = page(flow.restartKey);
    column.classList.add("odr-pagination-measuring");
    while (flow.index < flow.queue.length && (stillNear() || short())) {
      const item = flow.queue[flow.index],
        node = item.node,
        style = getComputedStyle(node);
      if (item.after === undefined) item.after = force(style.breakAfter);
      const master = !item.offset && node.getAttribute("data-odr-master-page");
      const marker = node.hasAttribute("data-odr-page-break");
      const breaks =
        options.explicitBreaks &&
        (flow.pendingBreak ||
          node.hasAttribute("data-odr-flow-break") ||
          force(style.breakBefore));
      if (item.needsPage) {
        page(flow.current.next);
        item.needsPage = false;
      } else if (!marker && (master || breaks || flow.current.oversized)) {
        if (flow.current.count > 0)
          page(
            master
              ? master + (master === flow.current.master ? "" : "-first")
              : flow.current.next,
          );
        else if (
          master &&
          master !== flow.current.master &&
          templates[`${master}-first`]
        ) {
          flow.current.node.remove();
          flow.pages.pop();
          page(`${master}-first`);
        }
      }
      const simple =
        node.nodeName === "X-P" &&
        !node.hasAttribute("data-odr-source-bookmark") &&
        !Array.from(
          node.querySelectorAll(
            'img, svg, table, [data-odr-source-bookmark], [contenteditable="false"], [data-odr-frame]',
          ),
        ).some((n) => !n.closest(".odr-stroke"));
      if (simple && paragraph(item)) {
        if (item.offset === item.map.length) {
          flow.pendingBreak = options.explicitBreaks && item.after;
          ++flow.index;
        } else flow.pendingBreak = false;
      } else if (marker) {
        dropTail(item);
        flow.pendingBreak = options.explicitBreaks;
        ++flow.index;
      } else {
        const clone = fragment(item, item.offset, item.map.length);
        flow.current.body.appendChild(clone);
        const inFlow =
          style.position !== "absolute" && style.position !== "fixed";
        if (inFlow && !fits()) {
          if (flow.current.count > 0) {
            clone.remove();
            page(flow.current.next).body.appendChild(clone);
          }
          if (!fits()) {
            flow.current.oversized = true;
            ++flow.oversized;
            flow.current.node.style.minHeight = `${flow.current.node.offsetHeight}px`;
            flow.current.node.style.height = "auto";
            flow.current.body.style.flex = "0 0 auto";
            flow.current.node.setAttribute("data-odr-oversized", "");
          }
        }
        accept(item, clone, item.map.length);
        if (!inFlow) --flow.current.count;
        flow.pendingBreak = options.explicitBreaks && item.after;
        ++flow.index;
      }
      if (performance.now() >= deadline && !short()) break;
    }
    column.classList.remove("odr-pagination-measuring");
    view.restore(selection);
    restorePosition();
    if (
      flow.index === flow.queue.length ||
      viewportRect(flow.current.node).bottom >= window.innerHeight
    )
      column.style.removeProperty("min-height");
    // Shown while `viewport.js` fits the pages, which anchors the scroll on
    // what is visible; hidden again in the same task while the fitted text
    // does not reach the foot of the viewport and layout goes on.
    if (flow.opening) root.classList.add("odr-pagination-shown");
    report();
    if (flow.opening) {
      if (
        flow.index === flow.queue.length ||
        written() >= window.innerHeight ||
        !near()
      )
        flow.opening = false;
      else root.classList.remove("odr-pagination-shown");
    }
    if (flow.index < flow.queue.length && near()) schedule();
  },
);
