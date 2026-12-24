// The document's pages, laid out as the page ops arrange them.

import { arranged, changes, takesLast } from "./arrangement.ts";
import { changed, refused } from "./events.ts";
import { quarterTurns } from "./geometry.ts";
import { add, isPageOp, newId, pending } from "./history.ts";
import { turnBox } from "./overlay.ts";
import { frameOf, pages, sizeOf, turnOf } from "./page-boxes.ts";
import { redraw } from "./redraw.ts";
import type { PageChange, Slot } from "./types.ts";

interface SourcePage {
  page: number;
  element: HTMLElement;
}

// the pages as rendered, `[{page, element}]`, read before any is moved
let source: SourcePage[] | null = null;

function sourcePages(): SourcePage[] {
  if (source === null) {
    source = pages().map((element) => ({
      page: +element.getAttribute("data-odr-page")!,
      element,
    }));
  }
  return source;
}

export function arrangement(): Slot[] {
  return arranged(
    sourcePages().map((s) => s.page),
    pending,
  );
}

// what `shape` states, as a page has it of its own
const SHAPE = ["width", "height", "page", "--odr-pdf-print-height"];
const shapes = new WeakMap<HTMLElement, string[]>();
const sheets: Record<string, HTMLStyleElement> = {};

/// Sizes a page box, and the sheet it prints on, in css pixels.
function shape(page: HTMLElement, width: number, height: number) {
  const name = `odr-shaped-${Math.round(width * 100)}x${Math.round(height * 100)}`;
  if (!sheets[name]) {
    sheets[name] = document.createElement("style");
    sheets[name].textContent = `@page ${name}{size:${width}px ${height}px}`;
    document.head.appendChild(sheets[name]);
  }
  page.style.width = `${width}px`;
  page.style.height = `${height}px`;
  page.style.setProperty("page", name);
  // whole pixels, as core writes it
  page.style.setProperty("--odr-pdf-print-height", `${Math.floor(height)}px`);
}

/// Turns a rendered page's content in its frame, the page box swapping its
/// sides for an odd turn. The content of a page that has not loaded turns
/// once it has.
function turn(page: HTMLElement, degrees: number) {
  const q = quarterTurns(degrees);
  const frame = frameOf(page);
  const framed = frame !== page;
  if (
    q === turnOf(page) &&
    (q === 0 || !framed || frame.style.transform !== "")
  ) {
    return;
  }
  if (!shapes.has(page)) {
    shapes.set(
      page,
      SHAPE.map((name) => page.style.getPropertyValue(name)),
    );
  }
  shapes.get(page)!.forEach((value, i) => {
    page.style.setProperty(SHAPE[i], value);
  });
  if (framed) {
    frame.style.width = frame.style.height = frame.style.transform = "";
  }
  page.removeAttribute("data-odr-turn");
  if (q === 0) {
    return;
  }
  const w = getComputedStyle(page).width;
  const h = getComputedStyle(page).height;
  if (q % 2 === 1) {
    shape(page, parseFloat(h), parseFloat(w));
  }
  page.setAttribute("data-odr-turn", String(q));
  if (!framed) {
    return;
  }
  turnBox(frame, q, w, h);
}

const blanks: Record<string, HTMLElement> = {};
let anchor: Comment | null = null;
let laidOut: string | null = null;

/// The document's pages as `arrangement` has them, once any op has run. A
/// removed page is taken out of the document, so the viewport counts it out.
export function layOut() {
  if (anchor === null && !pending.some(isPageOp)) {
    return;
  }
  const all = sourcePages();
  if (all.length === 0) {
    return;
  }
  if (anchor === null) {
    const last = all[all.length - 1].element;
    anchor = document.createComment(" odr-pages ");
    last.parentNode!.insertBefore(anchor, last.nextSibling);
  }
  const parent = anchor.parentNode!;
  const slots = arrangement();
  const byPage: Record<number, HTMLElement> = {};
  all.forEach((s) => {
    byPage[s.page] = s.element;
  });
  slots.forEach((slot) => {
    if (slot.blank === undefined) {
      turn(byPage[slot.page], slot.rotate);
    }
  });
  const key = JSON.stringify(slots);
  if (key === laidOut) {
    return;
  }
  laidOut = key;
  const shown = slots.map((slot) => {
    if (slot.blank === undefined) {
      return byPage[slot.page];
    }
    if (!blanks[slot.blank]) {
      blanks[slot.blank] = document.createElement("div");
      blanks[slot.blank].className = "p odr-page";
      blanks[slot.blank].setAttribute("data-odr-blank", "");
    }
    return blanks[slot.blank];
  });
  let next: ChildNode = anchor;
  for (let i = shown.length - 1; i >= 0; --i) {
    if (shown[i].nextSibling !== next || shown[i].parentNode !== parent) {
      parent.insertBefore(shown[i], next);
    }
    next = shown[i];
  }
  all
    .map((s) => s.element)
    .concat(Object.keys(blanks).map((id) => blanks[id]))
    .forEach((element) => {
      if (element.parentNode && shown.indexOf(element) === -1) {
        element.remove();
      }
    });
  // a blank page takes the shape of the page before it, as the saved one
  // does, or of the first
  let model = shown.filter(
    (element) => !element.hasAttribute("data-odr-blank"),
  )[0];
  shown.forEach((element, i) => {
    if (!element.hasAttribute("data-odr-blank")) {
      model = element;
      return;
    }
    const size = sizeOf(model);
    if (quarterTurns(slots[i].rotate) % 2 === 1) {
      size.reverse();
    }
    shape(element, size[0], size[1]);
  });
  document.body.dispatchEvent(
    new CustomEvent("odr-pages-change", { bubbles: true }),
  );
}

/// Records a page op, if the arrangement can take it. A page of the source
/// always stays.
export function arrange(op: PageChange): boolean {
  const slots = arrangement();
  if (!changes(slots.length, op)) {
    return false;
  }
  if (takesLast(slots, op)) {
    refused("lastPage", op.index);
    return false;
  }
  // the arrangement names every page the document keeps, and this view does
  // not know them all
  if (document.body.hasAttribute("data-odr-partial")) {
    refused("partialDocument", op.index);
    return false;
  }
  add(Object.assign(op, { id: newId(), type: "page" as const }));
  redraw();
  changed();
  return true;
}
