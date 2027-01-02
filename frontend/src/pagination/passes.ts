// The passes over the text: starting, going on near the viewport, waiting and
// ending.

import { type Item, type PageBox } from "./pagination.ts";
import { Part, type Stop } from "../lifecycle.ts";
import type { Pagination } from "./pagination.ts";

function force(value: string): boolean {
  return /^(page|always|left|right|recto|verso)$/.test(value);
}

/// Whether @p node is a page break of its own.
function isBreak(node: Element): boolean {
  return node.hasAttribute("data-odr-page-break");
}

/// Whether @p node is a paragraph of text alone, which can go on over pages.
function splits(node: Element): boolean {
  return (
    node.nodeName === "X-P" &&
    !node.hasAttribute("data-odr-source-bookmark") &&
    !Array.from(
      node.querySelectorAll(
        'img, svg, table, [data-odr-source-bookmark], [contenteditable="false"], [data-odr-frame]',
      ),
    ).some((n) => !n.closest(".odr-stroke"))
  );
}

export class Passes extends Part<Pagination> {
  private get fill() {
    return this.owner.fill;
  }

  private get flow() {
    return this.owner.flow;
  }

  private get root() {
    return this.owner.root;
  }

  private get view() {
    return this.owner.view;
  }

  private frame: Stop | null = null;
  private timer: Stop | null = null;
  private started = false;
  restartPending = false;

  // What keeps the source shown.
  readonly suspended = { searching: false, printing: false };

  // Under `single`, the page shown and one asked for past those laid out,
  // which `viewport.js` states.
  private shownPage = 0;
  private wantedPage = -1;

  // The page `preparePrint` chose, kept laid out. -1 for none.
  private printedPage = -1;

  // The block and the offset in it a reading position asked for.
  private wantedText: { item: Item; offset: number } | null = null;

  readonly layOut = this.owner.revealing(() => {
    const first = !this.started;
    this.started = true;
    if (this.view.isComposing()) {
      this.restartPending = true;
      this.busy();
      return;
    }
    if (!first && !this.flow.active) {
      this.leaving();
    }
    this.restartPending = false;
    const selection = this.view.capture();
    // a relayout replaces pages already seen, which fade in only once
    const shown = this.flow.pages.length;
    this.stop();
    if (
      !this.owner.options.enabled ||
      this.suspended.printing ||
      this.suspended.searching
    ) {
      this.owner.report();
      return;
    }
    this.owner.source.normalizeSource();
    this.owner.original.querySelectorAll("[id]").forEach((n) => {
      n.setAttribute("data-odr-source-bookmark", n.id);
      n.removeAttribute("id");
    });
    this.flow.queue = this.owner.source.collect();
    this.flow.index = 0;
    this.flow.pendingBreak = false;
    this.flow.restartKey = "root";
    this.flow.replacingPages = shown;
    this.flow.queue.forEach((item) => {
      item.map = this.view.textMap(item.node);
      item.text = item.node.textContent;
      item.offset = 0;
      item.views = [];
      item.needsPage = false;
      item.after = undefined;
      this.owner.tails.tail(item, 0);
    });
    this.flow.active = true;
    this.owner.original.hidden = true;
    this.owner.original.setAttribute("contenteditable", "false");
    this.owner.original.setAttribute("aria-hidden", "true");
    this.root.classList.remove("odr-pages");
    this.root.classList.add("odr-pagination-active");
    this.decorations();
    this.view.discardRecords();
    this.view.restore(selection);
    this.schedule();
    this.owner.report();
  });

  /// Adds the page that @p item has to start on, if it may not go on the
  /// current one.
  private turnPage(item: Item, style: CSSStyleDeclaration) {
    const current = this.flow.current!;
    if (item.needsPage) {
      this.fill.page(current.next);
      item.needsPage = false;
      return;
    }
    const master =
      !item.offset && item.node.getAttribute("data-odr-master-page");
    const breaks =
      this.owner.options.explicitBreaks &&
      (this.flow.pendingBreak ||
        item.node.hasAttribute("data-odr-flow-break") ||
        force(style.breakBefore));
    if (isBreak(item.node) || !(master || breaks || current.oversized)) {
      return;
    }
    if (current.count > 0) {
      this.fill.page(
        master
          ? master + (master === current.master ? "" : "-first")
          : current.next,
      );
    } else if (
      master &&
      master !== current.master &&
      this.owner.templates[`${master}-first`]
    ) {
      current.node.remove();
      this.flow.pages.pop();
      this.fill.page(`${master}-first`);
    }
  }

  /// Puts what is left of @p item on one page, which grows where it is taller.
  private placeWhole(item: Item, style: CSSStyleDeclaration) {
    const clone = this.owner.source.fragment(
      item,
      item.offset,
      item.map.length,
    );
    this.flow.current!.body.appendChild(clone);
    const inFlow = style.position !== "absolute" && style.position !== "fixed";
    if (inFlow && !this.fill.fits()) {
      if (this.flow.current!.count > 0) {
        clone.remove();
        this.fill.page(this.flow.current!.next).body.appendChild(clone);
      }
      if (!this.fill.fits()) {
        const page = this.flow.current!;
        page.oversized = true;
        ++this.flow.oversized;
        page.node.style.minHeight = `${page.node.offsetHeight}px`;
        page.node.style.height = "auto";
        page.body.style.flex = "0 0 auto";
        page.node.setAttribute("data-odr-oversized", "");
      }
    }
    this.fill.accept(item, clone, item.map.length);
    if (!inFlow) {
      --this.flow.current!.count;
    }
  }

  /// Ends the opening once the pages fill the viewport or no more will come,
  /// else hides them again.
  private endOpening() {
    if (!this.flow.opening) {
      return;
    }
    if (
      this.flow.index === this.flow.queue.length ||
      this.fill.written() >= this.context.port.height ||
      !this.near()
    ) {
      this.flow.opening = false;
    } else {
      this.root.classList.remove("odr-pagination-shown");
    }
  }

  /// Lays out for a frame's budget, and whatever that takes up to @p required,
  /// however far from the viewport.
  readonly step = this.owner.revealing(
    (restorePosition?: (() => void) | null, required?: Item | null) => {
      this.frame = null;
      const short = (): boolean =>
        !!required && this.flow.queue.indexOf(required) >= this.flow.index;
      if (
        !this.flow.active ||
        this.view.isComposing() ||
        !(this.near() || short())
      ) {
        return;
      }
      const selection = this.view.capture();
      // Without an edit, a step only adds pages at the frontier: text above it
      // stays put, and pending text below it has no anchor.
      restorePosition ??= this.owner.place.readingPosition(false);
      const deadline =
        performance.now() +
        (this.wantedText ||
        this.flow.pages.length <= this.printedPage + 1 ||
        (!this.owner.single && this.wantedPage >= 0)
          ? 40
          : 6);
      // A page keeps its height until it is oversized, so only a new or grown
      // page can carry the frontier away; scroll anchoring moves pages only while
      // the frontier is above the viewport, where it stays near either way.
      let measured: PageBox | null = null;
      let wasNear = true;
      const stillNear = (): boolean => {
        if (this.flow.current !== measured || this.flow.current!.oversized) {
          measured = this.flow.current;
          wasNear = this.near();
        }
        return wasNear;
      };
      this.flow.current ??= this.fill.page(this.flow.restartKey);
      this.owner.column.classList.add("odr-pagination-measuring");
      try {
        while (
          this.flow.index < this.flow.queue.length &&
          (stillNear() || short())
        ) {
          const item = this.flow.queue[this.flow.index];
          const style = getComputedStyle(item.node);
          item.after ??= force(style.breakAfter);
          this.turnPage(item, style);
          let done = true;
          let breaks = item.after;
          if (splits(item.node) && this.fill.paragraph(item)) {
            done = item.offset === item.map.length;
          } else if (isBreak(item.node)) {
            this.owner.tails.dropTail(item);
            breaks = true;
          } else {
            this.placeWhole(item, style);
          }
          this.flow.pendingBreak =
            done && this.owner.options.explicitBreaks && breaks;
          if (done) {
            ++this.flow.index;
          }
          if (performance.now() >= deadline && !short()) {
            break;
          }
        }
      } finally {
        this.owner.column.classList.remove("odr-pagination-measuring");
      }
      this.view.restore(selection);
      restorePosition();
      if (
        this.flow.index === this.flow.queue.length ||
        this.owner.place.viewportRect(this.flow.current.node).bottom >=
          this.context.port.bottom
      ) {
        this.owner.column.style.removeProperty("min-height");
      }
      // Shown while `viewport.js` fits the pages, which anchors the scroll on
      // what is visible; hidden again in the same task while the fitted text
      // does not reach the foot of the viewport and layout goes on.
      if (this.flow.opening) {
        this.root.classList.add("odr-pagination-shown");
      }
      this.owner.report();
      if (!this.flow.active) {
        // the host stopped it
        return;
      }
      this.endOpening();
      if (this.flow.index < this.flow.queue.length && this.near()) {
        this.schedule();
      }
    },
  );

  // WAI-ARIA's "still being updated": set while layout work is queued, so a
  // reader or a screenshot can wait for the pages to settle.
  busy() {
    if (this.frame || this.timer || this.restartPending) {
      this.root.setAttribute("aria-busy", "true");
    } else {
      this.root.removeAttribute("aria-busy");
    }
  }

  // From the attribute, as a pass reports before it queues the next.
  isBusy(): boolean {
    return this.root.hasAttribute("aria-busy");
  }

  restartLater(delay: number) {
    if (this.timer) {
      this.timer();
    }
    this.timer = this.context.timeout(() => {
      this.timer = null;
      this.layOut();
    }, delay);
    this.busy();
  }

  readonly pause = () => {
    if (this.frame) {
      this.frame();
    }
    this.frame = null;
    if (this.timer) {
      this.timer();
    }
    this.timer = null;
    this.busy();
  };

  readonly invalidate = () => {
    if (this.flow.active) {
      this.restartLater(100);
    }
  };

  /// Says that what shows the text is about to change, for `viewport.js` to
  /// hold the reader's place over it.
  leaving() {
    this.context.dispatch("odr-pagination-leave", null);
  }

  stop() {
    if (!this.flow.active) {
      return;
    }
    this.leaving();
    if (this.view.finishComposition) {
      this.view.finishComposition();
    }
    this.pause();
    const selection = this.view.capture();
    this.flow.active = false;
    this.flow.pages.forEach((p) => {
      p.node.remove();
    });
    this.flow.pages = [];
    this.flow.current = null;
    this.flow.oversized = 0;
    this.owner.pending.textContent = "";
    this.owner.column.style.removeProperty("min-height");
    this.flow.queue.forEach((item) => {
      item.views = [];
      item.tail = null;
    });
    this.owner.original.hidden = false;
    this.owner.original.removeAttribute("contenteditable");
    this.owner.original.removeAttribute("aria-hidden");
    this.owner.original
      .querySelectorAll("[data-odr-source-bookmark]")
      .forEach((n) => {
        n.id = n.getAttribute("data-odr-source-bookmark")!;
        n.removeAttribute("data-odr-source-bookmark");
      });
    this.root.classList.remove("odr-pagination-active");
    this.root.classList.toggle("odr-pages", this.flow.wasColumn);
    this.context.root.classList.toggle("odr-background", this.flow.wasBackdrop);
    this.view.discardRecords();
    this.view.restore(selection);
  }

  decorations() {
    this.root.classList.toggle(
      "odr-pagination-borders",
      this.owner.options.showPageBorders,
    );
    this.root.classList.toggle(
      "odr-pagination-animate",
      this.owner.options.animate,
    );
    if (this.flow.active) {
      this.context.root.classList.toggle(
        "odr-background",
        this.owner.options.showPageBorders,
      );
    }
  }

  /// Starts, unless a host did already.
  readonly open = () => {
    if (!this.started) {
      this.layOut();
    }
  };

  private near(): boolean {
    if (this.flow.current === null) {
      return true;
    }
    // the page to turn to next is there
    if (
      this.owner.single &&
      this.flow.pages.length <= Math.max(this.shownPage, this.wantedPage) + 2
    ) {
      return true;
    }
    if (
      this.flow.pages.length <=
      Math.max(this.wantedPage, this.printedPage) + 1
    ) {
      return true;
    }
    if (
      this.wantedText &&
      !this.laidOut(this.wantedText.item, this.wantedText.offset)
    ) {
      return true;
    }
    if (this.owner.single) {
      return false;
    }
    const port = this.context.port;
    const page = this.owner.place.viewportRect(this.flow.current.node);
    // a page counts for no more than a viewport, as one of more than three
    // would stay empty
    return (
      Math.min(page.bottom, page.top + port.height) < port.top + port.height * 3
    );
  }

  private laidOut(item: Item, offset: number): boolean {
    const at = this.flow.queue.indexOf(item);
    return (
      at < this.flow.index || (at === this.flow.index && offset < item.offset)
    );
  }

  /// What shows the text at @p offset of the block @p element. Null where it
  /// is not laid out yet, which this asks for; null as @p element ends that.
  readonly shownAt = (
    element: Element | null,
    offset?: number,
  ): HTMLElement | null => {
    const item = element && this.owner.source.sources.get(element);
    this.wantedText = null;
    if (!this.flow.active || !item) {
      return null;
    }
    if (!this.laidOut(item, offset!)) {
      this.wantedText = { item, offset: offset! };
      this.schedule();
      return null;
    }
    return (
      item.views.find((shown) => this.view.mapping(shown)!.end > offset!) ??
      item.views[item.views.length - 1] ??
      null
    );
  };

  showPage(index: number | null) {
    if (!this.owner.single) {
      return;
    }
    if (index !== null) {
      this.shownPage = index;
    }
    this.schedule();
  }

  wantPage(index: number) {
    this.wantedPage = index;
    this.schedule();
  }

  printPage(index: number) {
    this.printedPage = index;
    this.schedule();
  }

  readonly schedule = () => {
    if (
      !this.flow.active ||
      this.frame ||
      this.view.isComposing() ||
      (this.flow.current !== null && this.flow.index === this.flow.queue.length)
    ) {
      return;
    }
    this.frame = this.context.frame(() => {
      try {
        this.step();
      } finally {
        this.busy();
      }
      if (!this.isBusy()) {
        this.owner.tell();
      }
    });
    this.busy();
  };
}
