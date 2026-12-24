// Turning to a page, by a call, a key, the caret or the scroll, and telling
// who follows the current one.

import type { PageChangeDetail } from "../../page-api";
import { type SourcePoint } from "../odr.ts";
import { hashedIndex } from "./hash.ts";
import { defaultTimeout } from "./time-limit.ts";
import { Part, type Stop } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

export class Turns extends Part<Viewport> {
  private reported: PageChangeDetail | null = null;
  private stopHash: Stop | null = null;

  // A timer, not a frame: a page in the background gets few frames, and its
  // host still wants to know.
  private tracking = false;

  // The hash follows the current page, late: a browser limits how often a
  // page may replace its history entry, and a scroll passes many pages.
  private writeHash() {
    if (!this.context.whole) {
      return;
    }
    if (this.stopHash !== null) {
      this.stopHash();
    }
    this.stopHash = this.context.timeout(() => {
      if (this.owner.pages.currentPage === null) {
        return;
      }
      const hash = `#page=${this.owner.pages.pageIndex(this.owner.pages.currentPage) + 1}`;
      if (window.location.hash === hash) {
        return;
      }
      try {
        history.replaceState(history.state, "", hash);
      } catch (e) {
        // an `about:srcdoc` frame has no URL of its own to write
      }
    }, 250);
  }

  private pageChanged() {
    const page =
      this.owner.pages.currentPage === null
        ? null
        : this.owner.pages.pageIndex(this.owner.pages.currentPage);
    const count = this.owner.pageList.length;
    if (
      this.reported !== null &&
      this.reported.page === page &&
      this.reported.count === count
    ) {
      return;
    }
    this.reported = { page, count };
    this.writeHash();
    // for the page's own scripts: the sheet scripts follow the sheet shown
    this.context.dispatch("odr-page-change", { page, count });
    this.context.emit("onPageChange", { page, count });
  }

  // Makes @p page current: shown under `single`, and with @p scroll, scrolled
  // to its top.
  private turnTo(page: Element, scroll: boolean) {
    this.owner.pages.mark(page);
    // a settling run would scroll back to where the reader was, and what it
    // guards against would move @p page
    let late = this.owner.hold.shifting;
    this.owner.hold.taken();
    this.owner.chunks.showChunk(page);
    if (this.owner.single) {
      [
        this.owner.pageList[this.owner.pages.currentIndex - 1],
        this.owner.pageList[this.owner.pages.currentIndex + 1],
      ].forEach((neighbour) => {
        if (neighbour !== undefined) {
          this.owner.chunks.load(neighbour);
        }
      });
      // a page of another size fits anew
      if (this.owner.fit.measures && this.owner.fit.pinned === null) {
        const before = this.owner.fit.fit;
        this.owner.fit.refit();
        if (this.owner.fit.fit !== before) {
          this.owner.fit.zoomBody(this.owner.fit.applied());
          late = true;
          this.owner.fit.notify();
        }
      }
    }
    if (scroll) {
      page.scrollIntoView({ block: "start", inline: "nearest" });
      if (late) {
        this.owner.hold.hold({
          element: page,
          x: null,
          y: this.owner.boxes.boxOf(page).top,
          top: false,
          intoX: 0,
          intoY: 0,
        });
      }
    }
    this.owner.hold.remember();
    this.pageChanged();
  }

  // Lays out the chunk that holds @p element, and under `single`, turns to its
  // page.
  showElement(element: Element) {
    const page = this.owner.single ? element.closest(".odr-page") : null;
    if (page !== null && page !== this.owner.pages.currentPage) {
      this.turnTo(page, false);
    }
    this.owner.chunks.showChunk(element);
  }

  // The current page under `continuous`: while the place turned to is held,
  // that page, whatever the browser scrolls to in between.
  readPage(): Element | null {
    return this.owner.hold.restoring &&
      this.owner.hold.held !== null &&
      this.owner.hold.held.element === this.owner.pages.currentPage
      ? this.owner.pages.currentPage
      : this.owner.pages.topPage();
  }

  private readonly track = () => {
    if (this.tracking) {
      return;
    }
    this.tracking = true;
    this.context.timeout(() => {
      this.tracking = false;
      const page = this.readPage();
      if (page !== null && page !== this.owner.pages.currentPage) {
        this.owner.pages.mark(page);
        this.pageChanged();
      }
    }, 100);
  };

  // An insert, a removal, a move or their undo: a removed current page
  // hands over to the one now in its place, else the one before.
  private readonly refreshPages = () => {
    const previous = this.owner.fit.applied();
    this.owner.pages.markAlone();
    this.owner.fit.paginationFit();
    if (this.owner.fit.measures && this.owner.fit.pinned === null)
      this.owner.fit.refit();
    // Ordinary edits must not restart scroll restoration at an unchanged fit.
    if (Math.abs(this.owner.fit.applied() - previous) > 0.000001) {
      this.owner.hold.apply(this.owner.hold.anchor());
    }
    if (
      this.owner.pages.wantedPage !== null &&
      (this.owner.pageList[this.owner.pages.wantedPage] ||
        !this.owner.pages.paginating())
    ) {
      const index = Math.min(
        this.owner.pages.wantedPage,
        this.owner.pageList.length - 1,
      );
      this.owner.pages.want(null);
      if (index >= 0 && this.owner.seeker.seeking === null) {
        this.turnTo(this.owner.pageList[index], true);
        return;
      }
    }
    if (this.owner.pages.keepCurrent()) {
      this.pageChanged();
    }
  };

  // The page of a paginated text the caret is on.
  private caretPage(): Element | null {
    const selection = window.getSelection();
    const node = selection && selection.focusNode;
    const element =
      node && (node.nodeType === 1 ? (node as Element) : node.parentElement);
    const page = element && element.closest(".odr-page");
    return page &&
      this.owner.paginationRoot !== null &&
      this.owner.paginationRoot.contains(page)
      ? page
      : null;
  }

  // Typing past the foot of the page or an undo elsewhere; not a relayout
  // that puts the caret back on its page while the reader is on another.
  private followCaret() {
    let caretAt: SourcePoint | null = null;
    this.context.listen(document, "selectionchange", () => {
      const page = this.caretPage();
      if (page === null) {
        return;
      }
      const selection = window.getSelection()!;
      const at = this.api.documentView!.sourcePoint(
        selection.focusNode,
        selection.focusOffset,
      );
      const same =
        at !== null &&
        caretAt !== null &&
        at.element === caretAt.element &&
        at.offset === caretAt.offset;
      caretAt = at;
      if (same) {
        return;
      }
      if (page !== this.owner.pages.currentPage) {
        this.turnTo(page, true);
      }
    });
  }

  private startKeys() {
    const keys = (
      this.owner.body.getAttribute("data-odr-keyboard") || ""
    ).split(" ");
    if (this.owner.single && keys.indexOf("navigation") !== -1) {
      this.context.listen(document, "keydown", (event) => {
        const target = event.target as HTMLElement | null;
        if (
          event.defaultPrevented ||
          event.altKey ||
          event.ctrlKey ||
          event.metaKey ||
          event.shiftKey ||
          this.owner.pages.currentPage === null ||
          (target !== null &&
            (target.isContentEditable ||
              /^(INPUT|TEXTAREA|SELECT)$/.test(target.nodeName)))
        ) {
          return;
        }
        const index = this.owner.pages.pageIndex(this.owner.pages.currentPage);
        let next: number;
        switch (event.key) {
          case "ArrowRight":
          case "PageDown":
            next = index + 1;
            break;
          case "ArrowLeft":
          case "PageUp":
            next = index - 1;
            break;
          case "Home":
            next = 0;
            break;
          case "End":
            next = this.owner.pages.paginating()
              ? Number.MAX_SAFE_INTEGER
              : this.owner.pageList.length - 1;
            break;
          default:
            return;
        }
        if (this.api.setPage(next)) {
          event.preventDefault();
        }
      });
    }
  }

  startTurns() {
    if (
      this.owner.paginationRoot === null &&
      this.owner.pageList.length === 0
    ) {
      return;
    }
    this.reported = {
      page:
        this.owner.pages.currentPage === null
          ? null
          : this.owner.pages.pageIndex(this.owner.pages.currentPage),
      count: this.owner.pageList.length,
    };
    this.context.dispatch("odr-page-change", this.reported);
    // under `single`, loads the neighbours of the page it opens at
    if (
      this.owner.pages.currentPage !== null &&
      (this.owner.single || this.owner.pages.opening !== null)
    ) {
      this.turnTo(this.owner.pages.currentPage, !this.owner.single);
    }
    if (!this.owner.single) {
      this.context.listen(window, "scroll", this.track, { passive: true });
    }
    this.context.listen(window, "hashchange", () => {
      const index = hashedIndex(this.owner.hash());
      if (
        index !== null &&
        index !== this.owner.pages.pageIndex(this.owner.pages.currentPage)
      ) {
        this.api.setPage(index);
      }
    });

    this.context.listen(this.context.root, "odr-pagination-change", () => {
      this.refreshPages();
      if (this.owner.seeker.seeking !== null) {
        this.owner.seeker.seek();
      }
    });
    // a pdf page turned, which changes no child
    this.context.listen(
      this.context.root,
      "odr-pages-change",
      this.refreshPages,
    );
    if (this.owner.single && this.owner.paginationRoot !== null) {
      this.followCaret();
    }
    if (
      typeof MutationObserver === "function" &&
      this.owner.pageList.length > 0
    ) {
      const observer = new MutationObserver(this.refreshPages);
      observer.observe(this.owner.pageList[0].parentNode!, { childList: true });
      this.context.own(() => observer.disconnect());
    }
    this.startKeys();
  }

  // under `continuous`, a page that pagination has yet to reach
  askForHashedPage() {
    if (
      !this.owner.single &&
      this.owner.pageList.length === 0 &&
      this.owner.pages.paginating()
    ) {
      const hashed = hashedIndex(this.owner.hash());
      if (hashed !== null && hashed > 0) {
        this.api.setPage(hashed);
      }
    }
  }

  start() {
    this.api.getPageCount = () => {
      return this.owner.pageList.length;
    };

    // The shown page under `single`, the one at the top of the viewport under
    // `continuous`; null without pages.
    this.api.getPage = () => {
      const page = this.owner.single
        ? this.owner.pages.currentPage
        : this.readPage();
      return page === null ? null : this.owner.pages.pageIndex(page);
    };

    // False for an index that names no page. A page that text pagination has yet
    // to reach is turned to once it is there, and the last one if the text ends
    // before.
    this.api.setPage = (index) => {
      if (
        typeof index !== "number" ||
        index !== Math.floor(index) ||
        index < 0
      ) {
        return false;
      }
      const page = this.owner.pageList[index];
      if (page === undefined) {
        if (!this.owner.pages.paginating()) {
          return false;
        }
        this.owner.seeker.endSeek();
        if (this.owner.single) {
          this.owner.pages.want(index);
        } else {
          this.owner.seeker.seekTo({ page: index }, null, defaultTimeout, null);
        }
        return true;
      }
      this.owner.seeker.endSeek();
      if (this.owner.pages.wantedPage !== null) {
        this.owner.pages.want(null);
      }
      this.turnTo(page, true);
      return true;
    };
  }
}
