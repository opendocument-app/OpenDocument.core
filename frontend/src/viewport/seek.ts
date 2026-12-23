// Going to a reading position and holding it (`reading-position.md`).

import type {
  PagePosition,
  ReadingPosition,
  TextPosition,
} from "../../page-api";
import { odr } from "../odr.ts";
import { boxOf } from "./boxes.ts";
import { body, pageList, single } from "./dom.ts";
import { type Anchor, hold, taken } from "./hold.ts";
import {
  type TextPlace,
  blockAt,
  eachLeaf,
  isUnloaded,
  leafAt,
  textBlocks,
  textLength,
} from "./leaves.ts";
import { currentIndex, paginating, want, wantedPage } from "./pages.ts";
import { leafBox, placeBox, textPosition } from "./position.ts";
import { defaultTimeout, timeLimit } from "./time-limit.ts";
import { showElement } from "./turns.ts";

/// A `setPosition` under way.
interface Seek {
  position: ReadingPosition;
  place: TextPlace | null;
  reached: boolean;
  resolve: ((reached: boolean) => void) | null;
  timer: number;
}

// The one to go to while `setPosition` is at it.
export let seeking: Seek | null = null;

// Where the line at @p offset of @p block is, as what `restore` takes, with
// @p y of it above the viewport; null while it is not laid out, undefined
// where nothing from there on in the block shows.
function placeInBlock(
  block: Element,
  offset: number,
  y: number,
): Anchor | null | undefined {
  let element: Element | null = block;
  if (odr.documentView && odr.documentView.active()) {
    element = odr.documentView.reach(block, offset);
    if (element === null) {
      return null;
    }
    offset -= odr.documentView.mapping(element)!.start;
  }
  const at = leafAt(element, offset);
  if (at === null) {
    return undefined;
  }
  let leaf = at.leaf;
  showElement(
    leaf.nodeType === Node.TEXT_NODE ? leaf.parentElement! : (leaf as Element),
  );
  if (isUnloaded(leaf)) {
    // it goes on once the chunk is filled
    return null;
  }
  let line = leafBox(leaf, at.offset);
  if (line.height === 0) {
    // collapsed white space, hidden or folded
    let passed = false;
    eachLeaf(element, (next) => {
      if (passed) {
        leaf = next;
        line = leafBox(leaf, 0);
      }
      passed = passed || next === at.leaf;
      return line.height > 0;
    });
    if (line.height === 0) {
      return undefined;
    }
  }
  // the closest box, as what is above it may yet change its height
  let holder =
    leaf.nodeType === Node.TEXT_NODE ? leaf.parentElement! : (leaf as Element);
  let box = boxOf(holder);
  if (box.height === 0) {
    holder = element;
    box = boxOf(holder);
  }
  // what was above the line elsewhere must not push it out of sight here
  const into = Math.max(
    y * line.height,
    -Math.min(
      window.innerHeight / 2,
      Math.max(0, window.innerHeight - line.height),
    ),
  );
  return {
    element: holder,
    x: null,
    y: 0,
    top: false,
    intoX: 0,
    intoY: box.height ? (line.top + into - box.top) / box.height : 0,
  };
}

// The same for @p place, or for the next block that shows, else the one
// before.
function placeOfText(place: TextPlace): Anchor | null {
  const blocks = place.blocks;
  let found = placeInBlock(blocks[place.index], place.offset, place.y);
  for (let i = place.index + 1; found === undefined && i < blocks.length; ++i) {
    found = placeInBlock(blocks[i], 0, 0);
  }
  for (let i = place.index - 1; found === undefined && i >= 0; --i) {
    found = placeInBlock(blocks[i], 0, 0);
  }
  return found === undefined ? null : found;
}

function placeOfPage(position: PagePosition): Anchor | null {
  let page: Element | null = pageList[position.page];
  if (page === undefined && paginating()) {
    if (wantedPage !== position.page) {
      want(position.page);
    }
    return null;
  }
  page = page || pageList[pageList.length - 1] || null;
  if (page !== null) {
    showElement(page);
  }
  const element = page || body;
  const target: Anchor = {
    element,
    x: position.x === undefined ? null : 0,
    y: 0,
    top: false,
    intoX: position.x || 0,
    intoY: position.y || 0,
  };
  const rows = element.querySelectorAll(".odr-sheet-rows");
  if (position.y === undefined || rows.length === 0) {
    return target;
  }
  // the rows at the place, as those above may yet change their height
  const whole = placeBox(element);
  const top = whole.top + position.y * whole.height;
  let i = 0;
  while (i < rows.length - 1 && boxOf(rows[i]).bottom <= top) {
    ++i;
  }
  showElement(rows[i]);
  const box = boxOf(rows[i]);
  target.element = rows[i];
  target.intoY = box.height ? (top - box.top) / box.height : 0;
  return target;
}

export function seek() {
  const target = seeking!.place
    ? placeOfText(seeking!.place)
    : placeOfPage(seeking!.position as PagePosition);
  if (target === null) {
    return;
  }
  seeking!.reached = true;
  hold(target);
}

export function endSeek() {
  if (seeking === null) {
    return;
  }
  const ended = seeking;
  seeking = null;
  clearTimeout(ended.timer);
  if (wantedPage !== null && !ended.place) {
    want(null);
  }
  if (ended.place && odr.documentView && odr.documentView.active()) {
    odr.documentView.reach(null);
  }
  if (ended.resolve === null) {
    return;
  }
  ended.resolve(ended.reached);
  if (typeof odr.onPositionReached === "function") {
    odr.onPositionReached({ reached: ended.reached });
  }
}

// Goes to @p position, and to @p place in the text if it is one. A null
// @p resolve holds it without a word to the host.
function startSeek(
  position: ReadingPosition,
  place: TextPlace | null,
  limit: number,
  resolve: ((reached: boolean) => void) | null,
) {
  seeking = {
    position: Object.assign({}, position),
    place,
    reached: false,
    resolve,
    timer: setTimeout(endSeek, limit),
  };
}

// The page stood still at the place. A font that arrives lays it out anew.
export function settled() {
  if (seeking === null || !seeking.reached) {
    return;
  }
  if (document.fonts && document.fonts.status === "loading") {
    const waiting = seeking;
    document.fonts.ready.then(() => {
      if (seeking === waiting) {
        seek();
      }
    });
    return;
  }
  endSeek();
}

function isFraction(value: unknown): boolean {
  return value === undefined || (typeof value === "number" && isFinite(value));
}

// Goes to what `getPosition` answered, once it is laid out, and holds it
// until the page stands still or the reader does anything. Resolves whether
// it got there, at the latest after `timeout` milliseconds (30000).
odr.setPosition = function (
  position: Partial<TextPosition & PagePosition>,
  options,
) {
  endSeek();
  function whole(value: unknown): boolean {
    return typeof value === "number" && value >= 0 && value % 1 === 0;
  }
  let place: TextPlace | null = null;
  let valid = !!position && isFraction(position.x) && isFraction(position.y);
  if (valid && position.text !== undefined) {
    const blocks = whole(position.text) ? textBlocks() : null;
    place = blocks && blockAt(blocks, position.text);
    valid = place !== null;
  } else {
    valid = valid && whole(position.page);
  }
  if (!valid) {
    if (typeof odr.onPositionReached === "function") {
      odr.onPositionReached({ reached: false });
    }
    return Promise.resolve(false);
  }
  if (place !== null) {
    place.y = position.y || 0;
  }
  return new Promise((resolve) => {
    seekTo(position as ReadingPosition, place, timeLimit(options), resolve);
  });
};

// Goes to @p position, at @p place where it is in the text, and keeps at it
// until the page has brought it; @p resolve learns how that went, if given.
export function seekTo(
  position: ReadingPosition,
  place: TextPlace | null,
  limit: number,
  resolve: ((reached: boolean) => void) | null,
) {
  taken();
  if (wantedPage !== null) {
    want(null);
  }
  startSeek(position, place, limit, resolve);
  seek();
}

/// Goes to @p target once text pagination has laid it out; false where it is
/// on a page, or the text is not paginated.
export function seekPending(target: Element): boolean {
  const shown = target.closest(".odr-pagination-pending [data-odr-fragment]");
  if (shown === null) {
    return false;
  }
  const mapped = odr.documentView!.mapping(shown)!;
  const blocks = textBlocks()!;
  const index = blocks.indexOf(mapped.source);
  const offset = mapped.start + odr.documentView!.offsetIn(shown, target, 0);
  let text = offset;
  for (let i = 0; i < index; ++i) {
    text += textLength(blocks[i]);
  }
  seekTo({ text, y: 0 }, { blocks, index, offset, y: 0 }, defaultTimeout, null);
  return true;
}

// Anything the reader does ends the re-assertion of `hold.ts`.
export function interrupted() {
  taken();
  endSeek();
}

export function startInterrupts() {
  window.addEventListener("wheel", interrupted, { passive: true });
  window.addEventListener("touchstart", interrupted, { passive: true });
  // a finger down since before a relayout, once the place is there again
  window.addEventListener(
    "touchmove",
    () => {
      if (seeking !== null && seeking.reached) {
        interrupted();
      }
    },
    { passive: true },
  );
  window.addEventListener("keydown", interrupted);
  // dragging the scroll bar
  window.addEventListener("mousedown", interrupted, { passive: true });
}

export function startSeeking() {
  // Pagination lays the text out anew over several frames, and a scroll offset
  // is another place until it is done.
  document.addEventListener("odr-pagination-leave", () => {
    if (wantedPage !== null) {
      // the reader is on the way to another page
      return;
    }
    const top = window.scrollY <= 0 && (!single || currentIndex === 0);
    const blocks = seeking === null && !top ? textBlocks() : null;
    if (blocks === null) {
      return;
    }
    const position = textPosition(blocks);
    const place = blockAt(blocks, position.text);
    if (place !== null) {
      place.y = position.y;
      startSeek(position, place, defaultTimeout, null);
    }
  });

  // a chunk of the text, the one gone to or one above it
  document.addEventListener("odr-chunk-filled", () => {
    if (seeking !== null && seeking.place) {
      seek();
    }
  });
}
