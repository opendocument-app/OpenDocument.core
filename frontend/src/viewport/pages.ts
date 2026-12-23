// The pages of a paged view (`single-page-layout.md`), which of them is the
// current one, and the height for one that shows alone.

import { odr } from "../odr.ts";
import { boxOf } from "./boxes.ts";
import {
  body,
  pageList,
  paginationRoot,
  picture,
  root,
  single,
} from "./dom.ts";
import { hashedIndex } from "./hash.ts";

export let currentPage: Element | null = null;
// Where the current page was, to pick its neighbour once it is removed.
export let currentIndex = 0;

export let wantedPage: number | null = null;

// The page the URL names as the view opens.
export let opening: number | null = null;

export function pageIndex(page: Element | null): number {
  return Array.prototype.indexOf.call(pageList, page);
}

// The 0-based page `#page=N` names, or null for none or one past the last.
export function hashedPage(hash: string): number | null {
  const index = hashedIndex(hash);
  return index !== null && index >= 0 && index < pageList.length ? index : null;
}

// Whether text pagination may still add pages: under `single` a page past
// them is asked for, and turned to once it is there.
export function paginating(): boolean {
  const state = odr.pagination && odr.pagination.getState();
  return !!state && state.enabled && !state.complete;
}

export function want(index: number | null) {
  wantedPage = index;
  document.dispatchEvent(
    new CustomEvent("odr-page-wanted", {
      detail: { page: index === null ? -1 : index },
    }),
  );
}

// The height a page that shows alone is centred in. Not `100vh`, which leaves
// out what a webview gains by showing a wide page smaller, and not
// `innerHeight`, which changes as the reader pinches.
function stateHeight() {
  const probe = document.createElement("div");
  probe.style.cssText =
    "position:fixed;top:0;bottom:0;left:0;width:0;visibility:hidden";
  root.appendChild(probe);
  const height = Math.floor(probe.getBoundingClientRect().height);
  root.removeChild(probe);
  if (height > 0) {
    root.style.setProperty("--odr-view-height", `${height}px`);
  }
}

// A page of another width changes the height a webview shows, two frames
// later.
export function restateHeight() {
  if (picture || body.hasAttribute("data-odr-page-alone")) {
    requestAnimationFrame(() => {
      requestAnimationFrame(stateHeight);
    });
  }
}

// What a page that shows alone leaves free above it, which is no place in
// the document. One taller than the screen has the margin of any page.
export function aloneAbove(): number {
  const page = single ? currentPage : pageList[0];
  if (!page || !body.hasAttribute("data-odr-page-alone")) {
    return 0;
  }
  const box = boxOf(page);
  return box.height < window.innerHeight ? Math.max(0, box.top) : 0;
}

// One page shows: the current one under `single`, or the only one there is,
// once pagination is sure of that.
export function markAlone() {
  body.toggleAttribute(
    "data-odr-page-alone",
    single ? currentPage !== null : pageList.length === 1 && !paginating(),
  );
  restateHeight();
}

// Under `single`, the body naming a current page turns on the rule that
// hides the others; before it does, every page shows.
export function mark(page: Element) {
  if (currentPage !== null && currentPage !== page) {
    currentPage.classList.remove("odr-page-current");
  }
  currentPage = page;
  currentIndex = pageIndex(page);
  if (single) {
    page.classList.add("odr-page-current");
    body.setAttribute("data-odr-page-current", "");
  }
  markAlone();
}

// A removed current page hands over to the one now in its place, else the one
// before. False while a relayout has yet to reach its page again.
export function keepCurrent(): boolean {
  if (pageList.length === 0) {
    currentPage = null;
  } else if (currentPage === null || !currentPage.isConnected) {
    // a relayout has the page again once it reaches it
    if (pageList[currentIndex] || !paginating()) {
      mark(pageList[Math.min(currentIndex, pageList.length - 1)]);
    } else {
      return false;
    }
  } else {
    currentIndex = pageIndex(currentPage);
  }
  return true;
}

// The first page whose foot is below the top of the viewport, by more than
// the pixel a webview leaves of the page before after scrolling to one.
export function topPage(): Element | null {
  let low = 0;
  let high = pageList.length - 1;
  let found: Element | null = null;
  while (low <= high) {
    const middle = (low + high) >> 1;
    if (pageList[middle].getBoundingClientRect().bottom > 2) {
      found = pageList[middle];
      high = middle - 1;
    } else {
      low = middle + 1;
    }
  }
  return found;
}

export function startPageHeight() {
  if (picture || pageList.length > 0 || paginationRoot !== null) {
    stateHeight();
    window.addEventListener("resize", stateHeight);
    if (window.visualViewport) {
      window.visualViewport.addEventListener("resize", stateHeight);
    }
  }
}

// Before the fit is measured, which measures the shown page alone.
export function openPage() {
  opening = pageList.length > 0 ? hashedPage(window.location.hash) : null;
  if (pageList.length > 0) {
    mark(pageList[opening === null ? 0 : opening]);
  } else if (single && paginating()) {
    const asked = hashedIndex(window.location.hash);
    if (asked !== null && asked > 0) {
      want(asked);
    }
  }
}
