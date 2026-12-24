// The passes over the text: starting, going on near the viewport, waiting and
// ending.

import { type Item, type PageBox } from "./pagination.ts";
import { Part, type Stop } from "../lifecycle.ts";
import type { Pagination } from "./pagination.ts";

function force(value: string): boolean {
  return /^(page|always|left|right|recto|verso)$/.test(value);
}

export class Passes extends Part<Pagination> {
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

  // The block and the offset in it a reading position asked for.
  private wantedText: { item: Item; offset: number } | null = null;

  readonly layOut = this.owner.revealing(() => {
    const first = !this.started;
    this.started = true;
    if (this.owner.view.isComposing()) {
      this.restartPending = true;
      this.busy();
      return;
    }
    if (!first && !this.owner.flow.active) {
      this.leaving();
    }
    this.restartPending = false;
    const selection = this.owner.view.capture();
    // a relayout replaces pages already seen, which fade in only once
    const shown = this.owner.flow.pages.length;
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
    this.owner.flow.queue = this.owner.source.collect();
    this.owner.flow.index = 0;
    this.owner.flow.pendingBreak = false;
    this.owner.flow.restartKey = "root";
    this.owner.flow.replacingPages = shown;
    this.owner.flow.queue.forEach((item) => {
      item.map = this.owner.view.textMap(item.node);
      item.text = item.node.textContent;
      item.offset = 0;
      item.views = [];
      item.needsPage = false;
      item.after = undefined;
      this.owner.tails.tail(item, 0);
    });
    this.owner.flow.active = true;
    this.owner.original.hidden = true;
    this.owner.original.setAttribute("contenteditable", "false");
    this.owner.original.setAttribute("aria-hidden", "true");
    this.owner.root.classList.remove("odr-pages");
    this.owner.root.classList.add("odr-pagination-active");
    this.decorations();
    this.owner.view.discardRecords();
    this.owner.view.restore(selection);
    this.schedule();
    this.owner.report();
  });

  /// Lays out for a frame's budget, and whatever that takes up to @p required,
  /// however far from the viewport.
  readonly step = this.owner.revealing(
    (restorePosition?: (() => void) | null, required?: Item | null) => {
      this.frame = null;
      const short = (): boolean =>
        !!required &&
        this.owner.flow.queue.indexOf(required) >= this.owner.flow.index;
      if (
        !this.owner.flow.active ||
        this.owner.view.isComposing() ||
        !(this.near() || short())
      ) {
        return;
      }
      const selection = this.owner.view.capture();
      // Without an edit, a step only adds pages at the frontier: text above it
      // stays put, and pending text below it has no anchor.
      restorePosition ??= this.owner.place.readingPosition(false);
      const deadline =
        performance.now() +
        (this.wantedText || (!this.owner.single && this.wantedPage >= 0)
          ? 40
          : 6);
      // A page keeps its height until it is oversized, so only a new or grown
      // page can carry the frontier away; scroll anchoring moves pages only while
      // the frontier is above the viewport, where it stays near either way.
      let measured: PageBox | null = null;
      let wasNear = true;
      const stillNear = (): boolean => {
        if (
          this.owner.flow.current !== measured ||
          this.owner.flow.current!.oversized
        ) {
          measured = this.owner.flow.current;
          wasNear = this.near();
        }
        return wasNear;
      };
      this.owner.flow.current ??= this.owner.fill.page(
        this.owner.flow.restartKey,
      );
      this.owner.column.classList.add("odr-pagination-measuring");
      while (
        this.owner.flow.index < this.owner.flow.queue.length &&
        (stillNear() || short())
      ) {
        const item = this.owner.flow.queue[this.owner.flow.index];
        const node = item.node;
        const style = getComputedStyle(node);
        item.after ??= force(style.breakAfter);
        const master =
          !item.offset && node.getAttribute("data-odr-master-page");
        const marker = node.hasAttribute("data-odr-page-break");
        const breaks =
          this.owner.options.explicitBreaks &&
          (this.owner.flow.pendingBreak ||
            node.hasAttribute("data-odr-flow-break") ||
            force(style.breakBefore));
        if (item.needsPage) {
          this.owner.fill.page(this.owner.flow.current.next);
          item.needsPage = false;
        } else if (
          !marker &&
          (master || breaks || this.owner.flow.current.oversized)
        ) {
          if (this.owner.flow.current.count > 0) {
            this.owner.fill.page(
              master
                ? master +
                    (master === this.owner.flow.current.master ? "" : "-first")
                : this.owner.flow.current.next,
            );
          } else if (
            master &&
            master !== this.owner.flow.current.master &&
            this.owner.templates[`${master}-first`]
          ) {
            this.owner.flow.current.node.remove();
            this.owner.flow.pages.pop();
            this.owner.fill.page(`${master}-first`);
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
        if (simple && this.owner.fill.paragraph(item)) {
          if (item.offset === item.map.length) {
            this.owner.flow.pendingBreak =
              this.owner.options.explicitBreaks && item.after;
            ++this.owner.flow.index;
          } else {
            this.owner.flow.pendingBreak = false;
          }
        } else if (marker) {
          this.owner.tails.dropTail(item);
          this.owner.flow.pendingBreak = this.owner.options.explicitBreaks;
          ++this.owner.flow.index;
        } else {
          const clone = this.owner.source.fragment(
            item,
            item.offset,
            item.map.length,
          );
          this.owner.flow.current.body.appendChild(clone);
          const inFlow =
            style.position !== "absolute" && style.position !== "fixed";
          if (inFlow && !this.owner.fill.fits()) {
            if (this.owner.flow.current.count > 0) {
              clone.remove();
              this.owner.fill
                .page(this.owner.flow.current.next)
                .body.appendChild(clone);
            }
            if (!this.owner.fill.fits()) {
              this.owner.flow.current.oversized = true;
              ++this.owner.flow.oversized;
              this.owner.flow.current.node.style.minHeight = `${this.owner.flow.current.node.offsetHeight}px`;
              this.owner.flow.current.node.style.height = "auto";
              this.owner.flow.current.body.style.flex = "0 0 auto";
              this.owner.flow.current.node.setAttribute(
                "data-odr-oversized",
                "",
              );
            }
          }
          this.owner.fill.accept(item, clone, item.map.length);
          if (!inFlow) {
            --this.owner.flow.current.count;
          }
          this.owner.flow.pendingBreak =
            this.owner.options.explicitBreaks && item.after;
          ++this.owner.flow.index;
        }
        if (performance.now() >= deadline && !short()) {
          break;
        }
      }
      this.owner.column.classList.remove("odr-pagination-measuring");
      this.owner.view.restore(selection);
      restorePosition();
      if (
        this.owner.flow.index === this.owner.flow.queue.length ||
        this.owner.place.viewportRect(this.owner.flow.current.node).bottom >=
          this.context.port.bottom
      ) {
        this.owner.column.style.removeProperty("min-height");
      }
      // Shown while `viewport.js` fits the pages, which anchors the scroll on
      // what is visible; hidden again in the same task while the fitted text
      // does not reach the foot of the viewport and layout goes on.
      if (this.owner.flow.opening) {
        this.owner.root.classList.add("odr-pagination-shown");
      }
      this.owner.report();
      if (!this.owner.flow.active) {
        // the host stopped it
        return;
      }
      if (this.owner.flow.opening) {
        if (
          this.owner.flow.index === this.owner.flow.queue.length ||
          this.owner.fill.written() >= this.context.port.height ||
          !this.near()
        ) {
          this.owner.flow.opening = false;
        } else {
          this.owner.root.classList.remove("odr-pagination-shown");
        }
      }
      if (this.owner.flow.index < this.owner.flow.queue.length && this.near()) {
        this.schedule();
      }
    },
  );

  // WAI-ARIA's "still being updated": set while layout work is queued, so a
  // reader or a screenshot can wait for the pages to settle.
  busy() {
    if (this.frame || this.timer || this.restartPending) {
      this.owner.root.setAttribute("aria-busy", "true");
    } else {
      this.owner.root.removeAttribute("aria-busy");
    }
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
    if (this.owner.flow.active) {
      this.restartLater(100);
    }
  };

  /// Says that what shows the text is about to change, for `viewport.js` to
  /// hold the reader's place over it.
  leaving() {
    this.context.dispatch("odr-pagination-leave", null);
  }

  stop() {
    if (!this.owner.flow.active) {
      return;
    }
    this.leaving();
    if (this.owner.view.finishComposition) {
      this.owner.view.finishComposition();
    }
    this.pause();
    const selection = this.owner.view.capture();
    this.owner.flow.active = false;
    this.owner.flow.pages.forEach((p) => {
      p.node.remove();
    });
    this.owner.flow.pages = [];
    this.owner.flow.current = null;
    this.owner.flow.oversized = 0;
    this.owner.pending.textContent = "";
    this.owner.column.style.removeProperty("min-height");
    this.owner.flow.queue.forEach((item) => {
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
    this.owner.root.classList.remove("odr-pagination-active");
    this.owner.root.classList.toggle("odr-pages", this.owner.flow.wasColumn);
    this.context.root.classList.toggle(
      "odr-background",
      this.owner.flow.wasBackdrop,
    );
    this.owner.view.discardRecords();
    this.owner.view.restore(selection);
  }

  decorations() {
    this.owner.root.classList.toggle(
      "odr-pagination-borders",
      this.owner.options.showPageBorders,
    );
    this.owner.root.classList.toggle(
      "odr-pagination-animate",
      this.owner.options.animate,
    );
    if (this.owner.flow.active) {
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
    if (this.owner.flow.current === null) {
      return true;
    }
    // the page to turn to next is there
    if (
      this.owner.single &&
      this.owner.flow.pages.length <=
        Math.max(this.shownPage, this.wantedPage) + 2
    ) {
      return true;
    }
    if (this.owner.flow.pages.length <= this.wantedPage + 1) {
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
    return (
      this.owner.place.viewportRect(this.owner.flow.current.node).bottom <
      port.top + port.height * 3
    );
  }

  private laidOut(item: Item, offset: number): boolean {
    const at = this.owner.flow.queue.indexOf(item);
    return (
      at < this.owner.flow.index ||
      (at === this.owner.flow.index && offset < item.offset)
    );
  }

  /// What shows the text at @p offset of the block @p element. Null where it
  /// is not laid out yet, which this asks for; null as @p element ends that.
  readonly reach = (
    element: Element | null,
    offset?: number,
  ): HTMLElement | null => {
    const item = element && this.owner.source.sources.get(element);
    this.wantedText = null;
    if (!this.owner.flow.active || !item) {
      return null;
    }
    if (!this.laidOut(item, offset!)) {
      this.wantedText = { item, offset: offset! };
      this.schedule();
      return null;
    }
    return (
      item.views.find(
        (shown) => this.owner.view.mapping(shown)!.end > offset!,
      ) ??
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

  readonly schedule = () => {
    if (
      !this.owner.flow.active ||
      this.frame ||
      this.owner.view.isComposing() ||
      (this.owner.flow.current !== null &&
        this.owner.flow.index === this.owner.flow.queue.length)
    ) {
      return;
    }
    this.frame = this.context.frame(() => {
      this.step();
      this.busy();
    });
    this.busy();
  };
}
