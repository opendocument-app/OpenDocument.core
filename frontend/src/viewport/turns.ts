// Turning to a page, by a call, a key, the caret or the scroll, and telling
// who follows the current one.

import type { PageChangeDetail } from "../../page-api";
import { type SourcePoint, odr } from "../odr.ts";
import { boxOf } from "./boxes.ts";
import { load, showChunk } from "./chunks.ts";
import { body, pageList, paginationRoot, single } from "./dom.ts";
import {
  applied,
  fit,
  measures,
  notify,
  paginationFit,
  pinned,
  refit,
  zoomBody,
} from "./fit.ts";
import { hashedIndex } from "./hash.ts";
import {
  anchor,
  apply,
  held,
  hold,
  remember,
  restoring,
  shifting,
  taken,
} from "./hold.ts";
import {
  currentIndex,
  currentPage,
  keepCurrent,
  mark,
  markAlone,
  opening,
  pageIndex,
  paginating,
  topPage,
  want,
  wantedPage,
} from "./pages.ts";
import { endSeek, seek, seeking, seekTo } from "./seek.ts";
import { defaultTimeout } from "./time-limit.ts";

let reported: PageChangeDetail | null = null;
let hashTimer = 0;

// The hash follows the current page, late: a browser limits how often a
// page may replace its history entry, and a scroll passes many pages.
function writeHash() {
  clearTimeout(hashTimer);
  hashTimer = setTimeout(() => {
    if (currentPage === null) {
      return;
    }
    const hash = `#page=${pageIndex(currentPage) + 1}`;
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

function pageChanged() {
  const page = currentPage === null ? null : pageIndex(currentPage);
  const count = pageList.length;
  if (reported !== null && reported.page === page && reported.count === count) {
    return;
  }
  reported = { page, count };
  writeHash();
  // for the page's own scripts: the sheet scripts follow the sheet shown
  document.dispatchEvent(
    new CustomEvent("odr-page-change", {
      detail: { page, count },
    }),
  );
  if (typeof odr.onPageChange === "function") {
    odr.onPageChange({ page, count });
  }
}

// Makes @p page current: shown under `single`, and with @p scroll, scrolled
// to its top.
function turnTo(page: Element, scroll: boolean) {
  mark(page);
  // a settling run would scroll back to where the reader was, and what it
  // guards against would move @p page
  let late = shifting;
  taken();
  showChunk(page);
  if (single) {
    [pageList[currentIndex - 1], pageList[currentIndex + 1]].forEach(
      (neighbour) => {
        if (neighbour !== undefined) {
          load(neighbour);
        }
      },
    );
    // a page of another size fits anew
    if (measures && pinned === null) {
      const before = fit;
      refit();
      if (fit !== before) {
        zoomBody(applied());
        late = true;
        notify();
      }
    }
  }
  if (scroll) {
    page.scrollIntoView({ block: "start", inline: "nearest" });
    if (late) {
      hold({
        element: page,
        x: null,
        y: boxOf(page).top,
        top: false,
        intoX: 0,
        intoY: 0,
      });
    }
  }
  remember();
  pageChanged();
}

// Lays out the chunk that holds @p element, and under `single`, turns to its
// page.
export function showElement(element: Element) {
  const page = single ? element.closest(".odr-page") : null;
  if (page !== null && page !== currentPage) {
    turnTo(page, false);
  }
  showChunk(element);
}

// The current page under `continuous`: while the place turned to is held,
// that page, whatever the browser scrolls to in between.
export function readPage(): Element | null {
  return restoring && held !== null && held.element === currentPage
    ? currentPage
    : topPage();
}

// A timer, not a frame: a page in the background gets few frames, and its
// host still wants to know.
let tracking = 0;

function track() {
  if (tracking !== 0) {
    return;
  }
  tracking = setTimeout(() => {
    tracking = 0;
    const page = readPage();
    if (page !== null && page !== currentPage) {
      mark(page);
      pageChanged();
    }
  }, 100);
}

// An insert, a removal, a move or their undo: a removed current page
// hands over to the one now in its place, else the one before.
function refreshPages() {
  const previous = applied();
  markAlone();
  paginationFit();
  if (measures && pinned === null) refit();
  // Ordinary edits must not restart scroll restoration at an unchanged fit.
  if (Math.abs(applied() - previous) > 0.000001) {
    apply(anchor());
  }
  if (wantedPage !== null && (pageList[wantedPage] || !paginating())) {
    const index = Math.min(wantedPage, pageList.length - 1);
    want(null);
    if (index >= 0 && seeking === null) {
      turnTo(pageList[index], true);
      return;
    }
  }
  if (keepCurrent()) {
    pageChanged();
  }
}

// The page of a paginated text the caret is on.
function caretPage(): Element | null {
  const selection = window.getSelection();
  const node = selection && selection.focusNode;
  const element =
    node && (node.nodeType === 1 ? (node as Element) : node.parentElement);
  const page = element && element.closest(".odr-page");
  return page && paginationRoot !== null && paginationRoot.contains(page)
    ? page
    : null;
}

// Typing past the foot of the page or an undo elsewhere; not a relayout
// that puts the caret back on its page while the reader is on another.
function followCaret() {
  let caretAt: SourcePoint | null = null;
  document.addEventListener("selectionchange", () => {
    const page = caretPage();
    if (page === null) {
      return;
    }
    const selection = window.getSelection()!;
    const at = odr.documentView!.sourcePoint(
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
    if (page !== currentPage) {
      turnTo(page, true);
    }
  });
}

function startKeys() {
  const keys = (body.getAttribute("data-odr-keyboard") || "").split(" ");
  if (single && keys.indexOf("navigation") !== -1) {
    document.addEventListener("keydown", (event) => {
      const target = event.target as HTMLElement | null;
      if (
        event.defaultPrevented ||
        event.altKey ||
        event.ctrlKey ||
        event.metaKey ||
        event.shiftKey ||
        currentPage === null ||
        (target !== null &&
          (target.isContentEditable ||
            /^(INPUT|TEXTAREA|SELECT)$/.test(target.nodeName)))
      ) {
        return;
      }
      const index = pageIndex(currentPage);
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
          next = paginating() ? Number.MAX_SAFE_INTEGER : pageList.length - 1;
          break;
        default:
          return;
      }
      if (odr.setPage(next)) {
        event.preventDefault();
      }
    });
  }
}

export function startTurns() {
  if (paginationRoot === null && pageList.length === 0) {
    return;
  }
  reported = {
    page: currentPage === null ? null : pageIndex(currentPage),
    count: pageList.length,
  };
  document.dispatchEvent(
    new CustomEvent("odr-page-change", { detail: reported }),
  );
  // under `single`, loads the neighbours of the page it opens at
  if (currentPage !== null && (single || opening !== null)) {
    turnTo(currentPage, !single);
  }
  if (!single) {
    window.addEventListener("scroll", track, { passive: true });
  }
  window.addEventListener("hashchange", () => {
    const index = hashedIndex(window.location.hash);
    if (index !== null && index !== pageIndex(currentPage)) {
      odr.setPage(index);
    }
  });

  document.addEventListener("odr-pagination-change", () => {
    refreshPages();
    if (seeking !== null) {
      seek();
    }
  });
  // a pdf page turned, which changes no child
  document.addEventListener("odr-pages-change", refreshPages);
  if (single && paginationRoot !== null) {
    followCaret();
  }
  if (typeof MutationObserver === "function" && pageList.length > 0) {
    new MutationObserver(refreshPages).observe(pageList[0].parentNode!, {
      childList: true,
    });
  }
  startKeys();
}

odr.getPageCount = function () {
  return pageList.length;
};

// The shown page under `single`, the one at the top of the viewport under
// `continuous`; null without pages.
odr.getPage = function () {
  const page = single ? currentPage : readPage();
  return page === null ? null : pageIndex(page);
};

// False for an index that names no page. A page that text pagination has yet
// to reach is turned to once it is there, and the last one if the text ends
// before.
odr.setPage = function (index) {
  if (typeof index !== "number" || index !== Math.floor(index) || index < 0) {
    return false;
  }
  const page = pageList[index];
  if (page === undefined) {
    if (!paginating()) {
      return false;
    }
    endSeek();
    if (single) {
      want(index);
    } else {
      seekTo({ page: index }, null, defaultTimeout, null);
    }
    return true;
  }
  endSeek();
  if (wantedPage !== null) {
    want(null);
  }
  turnTo(page, true);
  return true;
};

// under `continuous`, a page that pagination has yet to reach
export function askForHashedPage() {
  if (!single && pageList.length === 0 && paginating()) {
    const hashed = hashedIndex(window.location.hash);
    if (hashed !== null && hashed > 0) {
      odr.setPage(hashed);
    }
  }
}
