// The pages of a paged view (`single-page-layout.md`), which of them is the
// current one, and the height for one that shows alone.

import { hashedIndex } from "./hash.ts";
import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

export class Pages extends Part<Viewport> {
  private get pageList() {
    return this.owner.pageList;
  }

  currentPage: Element | null = null;

  // Where the current page was, to pick its neighbour once it is removed.
  currentIndex = 0;
  wantedPage: number | null = null;

  // The page the URL names as the view opens.
  opening: number | null = null;

  pageIndex(page: Element | null): number {
    return Array.prototype.indexOf.call(this.pageList, page);
  }

  // The 0-based page `#page=N` names, or null for none or one past the last.
  hashedPage(hash: string): number | null {
    const index = hashedIndex(hash);
    return index !== null && index >= 0 && index < this.pageList.length
      ? index
      : null;
  }

  // Whether text pagination may still add pages: under `single` a page past
  // them is asked for, and turned to once it is there.
  paginating(): boolean {
    const state = this.api.pagination?.getState();
    return !!state && state.enabled && !state.complete;
  }

  want(index: number | null) {
    this.wantedPage = index;
    this.context.dispatch("odr-page-wanted", {
      page: index ?? -1,
    });
  }

  // The height a page that shows alone is centred in. Not `100vh`, which leaves
  // out what a webview gains by showing a wide page smaller, and not
  // `innerHeight`, which changes as the reader pinches.
  private windowHeight(): number {
    const probe = document.createElement("div");
    probe.style.cssText =
      "position:fixed;top:0;bottom:0;left:0;width:0;visibility:hidden";
    document.documentElement.appendChild(probe);
    const height = Math.floor(probe.getBoundingClientRect().height);
    document.documentElement.removeChild(probe);
    return height;
  }

  private readonly stateHeight = () => {
    const height =
      this.context.port.scroller === null
        ? this.windowHeight()
        : this.context.port.height;
    if (height > 0) {
      this.context.setStyle(
        this.context.root,
        "--odr-view-height",
        `${height}px`,
      );
    }
  };

  // A page of another width changes the height a webview shows, two frames
  // later.
  restateHeight() {
    if (
      this.owner.picture ||
      this.owner.body.hasAttribute("data-odr-page-alone")
    ) {
      this.context.frame(() => {
        this.context.frame(this.stateHeight);
      });
    }
  }

  // Where the document starts to show: below what a page that shows alone leaves
  // free above it, which is no place in it. One taller than the screen has the
  // margin of any page.
  shownTop(): number {
    const port = this.context.port;
    const page = this.owner.single ? this.currentPage : this.pageList[0];
    if (!page || !this.owner.body.hasAttribute("data-odr-page-alone")) {
      return port.top;
    }
    const box = this.owner.boxes.boxOf(page);
    return box.height < port.height ? Math.max(port.top, box.top) : port.top;
  }

  // One page shows: the current one under `single`, or the only one there is,
  // once pagination is sure of that.
  markAlone() {
    const alone = this.owner.single
      ? this.currentPage !== null
      : this.pageList.length === 1 && !this.paginating();
    this.context.setAttribute(
      this.owner.body,
      "data-odr-page-alone",
      alone ? "" : null,
    );
    this.restateHeight();
  }

  // Under `single`, the body naming a current page turns on the rule that
  // hides the others; before it does, every page shows.
  mark(page: Element) {
    if (this.currentPage !== null && this.currentPage !== page) {
      this.currentPage.classList.remove("odr-page-current");
    }
    this.currentPage = page;
    this.currentIndex = this.pageIndex(page);
    if (this.owner.single) {
      page.classList.add("odr-page-current");
      this.context.setAttribute(this.owner.body, "data-odr-page-current", "");
    }
    this.markAlone();
  }

  // A removed current page hands over to the one now in its place, else the one
  // before. False while a relayout has yet to reach its page again.
  keepCurrent(): boolean {
    if (this.pageList.length === 0) {
      this.currentPage = null;
    } else if (!this.currentPage?.isConnected) {
      // a relayout has the page again once it reaches it
      if (this.pageList[this.currentIndex] || !this.paginating()) {
        this.mark(
          this.pageList[Math.min(this.currentIndex, this.pageList.length - 1)],
        );
      } else {
        return false;
      }
    } else {
      this.currentIndex = this.pageIndex(this.currentPage);
    }
    return true;
  }

  // The first page whose foot is below the top of the viewport, by more than
  // the pixel a webview leaves of the page before after scrolling to one.
  topPage(from = this.context.port.top): Element | null {
    let low = 0;
    let high = this.pageList.length - 1;
    let found: Element | null = null;
    const top = from + 2;
    while (low <= high) {
      const middle = (low + high) >> 1;
      if (this.owner.boxes.boxOf(this.pageList[middle]).bottom > top) {
        found = this.pageList[middle];
        high = middle - 1;
      } else {
        low = middle + 1;
      }
    }
    return found;
  }

  // The page the reader is on: the top one, or the next where that shows more
  // and less than half of the top one is left. One taller than the screen
  // counts as whole once it fills it. Under a pinch zoom both go by what is on
  // screen.
  readPage(): Element | null {
    const screen = this.context.port.shown;
    const page = this.topPage(screen.top);
    const next = page && this.pageList[this.pageIndex(page) + 1];
    if (!page || !next) {
      return page;
    }
    const box = this.owner.boxes.boxOf(page);
    const shows = (at: { top: number; bottom: number }) =>
      Math.min(at.bottom, screen.bottom) - Math.max(at.top, screen.top);
    return shows(box) < Math.min(box.height, screen.bottom - screen.top) / 2 &&
      shows(this.owner.boxes.boxOf(next)) > shows(box)
      ? next
      : page;
  }

  startPageHeight() {
    this.context.own(() => {
      if (this.currentPage !== null) {
        this.currentPage.classList.remove("odr-page-current");
      }
    });
    if (
      this.owner.picture ||
      this.pageList.length > 0 ||
      this.owner.paginationRoot !== null
    ) {
      this.stateHeight();
      this.context.port.onResize(this.stateHeight);
      if (window.visualViewport) {
        this.context.listen(window.visualViewport, "resize", this.stateHeight);
      }
    }
  }

  // Before the fit is measured, which measures the shown page alone.
  openPage() {
    this.opening =
      this.pageList.length > 0 ? this.hashedPage(this.owner.hash()) : null;
    if (this.pageList.length > 0) {
      this.mark(this.pageList[this.opening ?? 0]);
    } else if (this.owner.single && this.paginating()) {
      const asked = hashedIndex(this.owner.hash());
      if (asked !== null && asked > 0) {
        this.want(asked);
      }
    }
  }
}
