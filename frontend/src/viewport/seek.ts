// Going to a reading position and holding it (`reading-position.md`).

import type {
  PagePosition,
  ReadingPosition,
  TextPosition,
} from "../../page-api";
import { type Anchor } from "./hold.ts";
import {
  type TextPlace,
  blockAt,
  eachLeaf,
  isUnloaded,
  leafAt,
  textLength,
} from "./leaves.ts";
import { defaultTimeout, timeLimit } from "./time-limit.ts";
import { Part, type Stop } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

/// A `setPosition` under way.
interface Target {
  position: ReadingPosition;
  place: TextPlace | null;
  reached: boolean;
  resolve: ((reached: boolean) => void) | null;
  stop: Stop;
}

function isFraction(value: unknown): boolean {
  return value === undefined || (typeof value === "number" && isFinite(value));
}

export class Seeker extends Part<Viewport> {
  // The one to go to while `setPosition` is at it.
  seeking: Target | null = null;

  // Where the line at @p offset of @p block is, as what `restore` takes, with
  // @p y of it above the viewport; null while it is not laid out, undefined
  // where nothing from there on in the block shows.
  private placeInBlock(
    block: Element,
    offset: number,
    y: number,
  ): Anchor | null | undefined {
    let element: Element | null = block;
    if (this.parts.documentView && this.parts.documentView.active()) {
      element = this.parts.documentView.reach(block, offset);
      if (element === null) {
        return null;
      }
      offset -= this.parts.documentView.mapping(element)!.start;
    }
    const at = leafAt(element, offset);
    if (at === null) {
      return undefined;
    }
    let leaf = at.leaf;
    this.owner.turns.showElement(
      leaf.nodeType === Node.TEXT_NODE
        ? leaf.parentElement!
        : (leaf as Element),
    );
    if (isUnloaded(leaf)) {
      // it goes on once the chunk is filled
      return null;
    }
    let line = this.owner.position.leafBox(leaf, at.offset);
    if (line.height === 0) {
      // collapsed white space, hidden or folded
      let passed = false;
      eachLeaf(element, (next) => {
        if (passed) {
          leaf = next;
          line = this.owner.position.leafBox(leaf, 0);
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
      leaf.nodeType === Node.TEXT_NODE
        ? leaf.parentElement!
        : (leaf as Element);
    let box = this.owner.boxes.boxOf(holder);
    if (box.height === 0) {
      holder = element;
      box = this.owner.boxes.boxOf(holder);
    }
    // what was above the line elsewhere must not push it out of sight here
    const into = Math.max(
      y * line.height,
      -Math.min(
        this.context.port.height / 2,
        Math.max(0, this.context.port.height - line.height),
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
  private placeOfText(place: TextPlace): Anchor | null {
    const blocks = place.blocks;
    let found = this.placeInBlock(blocks[place.index], place.offset, place.y);
    for (
      let i = place.index + 1;
      found === undefined && i < blocks.length;
      ++i
    ) {
      found = this.placeInBlock(blocks[i], 0, 0);
    }
    for (let i = place.index - 1; found === undefined && i >= 0; --i) {
      found = this.placeInBlock(blocks[i], 0, 0);
    }
    return found === undefined ? null : found;
  }

  private placeOfPage(position: PagePosition): Anchor | null {
    let page: Element | null = this.owner.pageList[position.page];
    if (page === undefined && this.owner.pages.paginating()) {
      if (this.owner.pages.wantedPage !== position.page) {
        this.owner.pages.want(position.page);
      }
      return null;
    }
    page = page || this.owner.pageList[this.owner.pageList.length - 1] || null;
    if (page !== null) {
      this.owner.turns.showElement(page);
    }
    const element = page || this.owner.body;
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
    const whole = this.owner.position.placeBox(element);
    const top = whole.top + position.y * whole.height;
    let i = 0;
    while (
      i < rows.length - 1 &&
      this.owner.boxes.boxOf(rows[i]).bottom <= top
    ) {
      ++i;
    }
    this.owner.turns.showElement(rows[i]);
    const box = this.owner.boxes.boxOf(rows[i]);
    target.element = rows[i];
    target.intoY = box.height ? (top - box.top) / box.height : 0;
    return target;
  }

  seek() {
    const target = this.seeking!.place
      ? this.placeOfText(this.seeking!.place)
      : this.placeOfPage(this.seeking!.position as PagePosition);
    if (target === null) {
      return;
    }
    this.seeking!.reached = true;
    this.owner.hold.hold(target);
  }

  readonly endSeek = () => {
    if (this.seeking === null) {
      return;
    }
    const ended = this.seeking;
    this.seeking = null;
    ended.stop();
    if (this.owner.pages.wantedPage !== null && !ended.place) {
      this.owner.pages.want(null);
    }
    if (
      ended.place &&
      this.parts.documentView &&
      this.parts.documentView.active()
    ) {
      this.parts.documentView.reach(null);
    }
    if (ended.resolve === null) {
      return;
    }
    ended.resolve(ended.reached);
    this.context.emit("onPositionReached", { reached: ended.reached });
  };

  // Goes to @p position, and to @p place in the text if it is one. A null
  // @p resolve holds it without a word to the host.
  private startSeek(
    position: ReadingPosition,
    place: TextPlace | null,
    limit: number,
    resolve: ((reached: boolean) => void) | null,
  ) {
    this.seeking = {
      position: Object.assign({}, position),
      place,
      reached: false,
      resolve,
      stop: this.context.timeout(this.endSeek, limit),
    };
  }

  // The page stood still at the place. A font that arrives lays it out anew.
  settled() {
    if (this.seeking === null || !this.seeking.reached) {
      return;
    }
    if (document.fonts && document.fonts.status === "loading") {
      const waiting = this.seeking;
      document.fonts.ready.then(() => {
        if (this.seeking === waiting) {
          this.seek();
        }
      });
      return;
    }
    this.endSeek();
  }

  // Goes to @p position, at @p place where it is in the text, and keeps at it
  // until the page has brought it; @p resolve learns how that went, if given.
  seekTo(
    position: ReadingPosition,
    place: TextPlace | null,
    limit: number,
    resolve: ((reached: boolean) => void) | null,
  ) {
    this.owner.hold.taken();
    if (this.owner.pages.wantedPage !== null) {
      this.owner.pages.want(null);
    }
    this.startSeek(position, place, limit, resolve);
    this.seek();
  }

  /// Goes to @p target once text pagination has laid it out; false where it is
  /// on a page, or the text is not paginated.
  seekPending(target: Element): boolean {
    const shown = target.closest(".odr-pagination-pending [data-odr-fragment]");
    if (shown === null) {
      return false;
    }
    const mapped = this.parts.documentView!.mapping(shown)!;
    const blocks = this.owner.leaves.textBlocks()!;
    const index = blocks.indexOf(mapped.source);
    const offset =
      mapped.start + this.parts.documentView!.offsetIn(shown, target, 0);
    let text = offset;
    for (let i = 0; i < index; ++i) {
      text += textLength(blocks[i]);
    }
    this.seekTo(
      { text, y: 0 },
      { blocks, index, offset, y: 0 },
      defaultTimeout,
      null,
    );
    return true;
  }

  // Anything the reader does ends the re-assertion of `hold.ts`.
  readonly interrupted = () => {
    this.owner.hold.taken();
    this.endSeek();
  };

  startInterrupts() {
    this.context.own(this.endSeek);
    const pressed = (event: Event) => {
      if (this.context.reaches(event.target)) {
        this.interrupted();
      }
    };
    this.context.listen(window, "wheel", pressed, { passive: true });
    this.context.listen(window, "touchstart", pressed, { passive: true });
    // a finger down since before a relayout, once the place is there again
    this.context.listen(
      window,
      "touchmove",
      (event) => {
        if (this.seeking !== null && this.seeking.reached) {
          pressed(event);
        }
      },
      { passive: true },
    );
    this.context.listenToKeys(this.interrupted);
    // dragging the scroll bar
    this.context.listen(window, "mousedown", pressed, { passive: true });
  }

  startSeeking() {
    // Pagination lays the text out anew over several frames, and a scroll offset
    // is another place until it is done.
    this.context.listen(this.context.root, "odr-pagination-leave", () => {
      if (this.owner.pages.wantedPage !== null) {
        // the reader is on the way to another page
        return;
      }
      const top =
        this.context.port.scrollY <= 0 &&
        (!this.owner.single || this.owner.pages.currentIndex === 0);
      const blocks =
        this.seeking === null && !top ? this.owner.leaves.textBlocks() : null;
      if (blocks === null) {
        return;
      }
      const position = this.owner.position.textPosition(blocks);
      const place = blockAt(blocks, position.text);
      if (place !== null) {
        place.y = position.y;
        this.startSeek(position, place, defaultTimeout, null);
      }
    });

    // a chunk of the text, the one gone to or one above it
    this.context.listen(this.context.root, "odr-chunk-filled", () => {
      if (this.seeking !== null && this.seeking.place) {
        this.seek();
      }
    });
  }

  start() {
    // Goes to what `getPosition` answered, once it is laid out, and holds it
    // until the page stands still or the reader does anything. Resolves whether
    // it got there, at the latest after `timeout` milliseconds (30000).
    this.api.setPosition = (
      position: Partial<TextPosition & PagePosition>,
      options,
    ) => {
      this.endSeek();
      function whole(value: unknown): boolean {
        return typeof value === "number" && value >= 0 && value % 1 === 0;
      }
      let place: TextPlace | null = null;
      let valid =
        !!position && isFraction(position.x) && isFraction(position.y);
      if (valid && position.text !== undefined) {
        const blocks = whole(position.text)
          ? this.owner.leaves.textBlocks()
          : null;
        place = blocks && blockAt(blocks, position.text);
        valid = place !== null;
      } else {
        valid = valid && whole(position.page);
      }
      if (!valid) {
        this.context.emit("onPositionReached", { reached: false });
        return Promise.resolve(false);
      }
      if (place !== null) {
        place.y = position.y || 0;
      }
      return new Promise((resolve) => {
        this.seekTo(
          position as ReadingPosition,
          place,
          timeLimit(options),
          resolve,
        );
      });
    };
  }
}
