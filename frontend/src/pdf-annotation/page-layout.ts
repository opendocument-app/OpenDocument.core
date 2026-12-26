// The document's pages, laid out as the page ops arrange them.

import { arranged, changes, takesLast } from "./arrangement.ts";
import { quarterTurns } from "./geometry.ts";
import { isPageOp } from "./history.ts";
import { turnBox } from "./overlay.ts";
import { frameOf, sizeOf, turnOf } from "./page-boxes.ts";
import type { PageChange, Slot } from "./types.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

interface SourcePage {
  page: number;
  element: HTMLElement;
}

// what `shape` states, as a page has it of its own
const SHAPE = ["width", "height", "page", "--odr-pdf-print-height"];

export class PageLayout extends Part<Annotations> {
  // the pages as rendered, `[{page, element}]`, read before any is moved
  private source: SourcePage[] | null = null;
  private readonly shapes = new WeakMap<HTMLElement, string[]>();
  private readonly sheets: Record<string, HTMLStyleElement> = {};
  private readonly blanks: Record<string, HTMLElement> = {};
  private anchor: Comment | null = null;
  private laidOut: string | null = null;

  private sourcePages(): SourcePage[] {
    this.source ??= this.owner.pageBoxes.pages().map((element) => ({
      page: +element.getAttribute("data-odr-page")!,
      element,
    }));
    return this.source;
  }

  /// Takes out what `layOut` put in, once no op is pending.
  clear() {
    this.anchor?.remove();
    Object.keys(this.sheets).forEach((name) => this.sheets[name].remove());
  }

  arrangement(): Slot[] {
    return arranged(
      this.sourcePages().map((s) => s.page),
      this.owner.history.pending,
    );
  }

  /// Sizes a page box, and the sheet it prints on, in css pixels.
  shape(page: HTMLElement, width: number, height: number) {
    const name = `odr-shaped-${Math.round(width * 100)}x${Math.round(height * 100)}`;
    if (!this.sheets[name]) {
      this.sheets[name] = document.createElement("style");
      this.sheets[name].textContent =
        `@page ${name}{size:${width}px ${height}px}`;
      document.head.appendChild(this.sheets[name]);
    }
    page.style.width = `${width}px`;
    page.style.height = `${height}px`;
    page.style.setProperty("page", name);
    // whole pixels, as core writes it
    page.style.setProperty("--odr-pdf-print-height", `${Math.floor(height)}px`);
  }

  /// Gives @p element, @p page or a clone of it, the shape @p page was rendered
  /// in.
  unturn(element: HTMLElement, page: HTMLElement) {
    this.shapes.get(page)?.forEach((value, i) => {
      element.style.setProperty(SHAPE[i], value);
    });
    const frame = frameOf(element);
    if (frame !== element) {
      frame.style.width = frame.style.height = "";
      frame.style.transform = frame.style.transformOrigin = "";
    }
    element.removeAttribute("data-odr-turn");
  }

  /// What shows each of @p slots. The first slot with a page of the document
  /// has the page itself, which can be marked, and any other a copy.
  private elementsOf(slots: Slot[]): HTMLElement[] {
    const byPage: Record<number, HTMLElement> = {};
    this.sourcePages().forEach((s) => {
      byPage[s.page] = s.element;
    });
    const seen: Record<string, number> = {};
    return slots.map((slot) => {
      if (slot.blank !== undefined) {
        return this.blankOf(slot.blank);
      }
      const key = `${slot.source ?? ""}:${slot.page}`;
      const nth = seen[key] ?? 0;
      seen[key] = nth + 1;
      if (slot.source !== undefined) {
        return this.owner.addedPages.placeOf(
          { source: slot.source, page: slot.page },
          nth,
        );
      }
      const page = byPage[slot.page];
      return nth === 0
        ? page
        : this.owner.addedPages.copyOf(page, slot.page, nth - 1);
    });
  }

  private blankOf(id: number | string): HTMLElement {
    if (!this.blanks[id]) {
      this.blanks[id] = document.createElement("div");
      this.blanks[id].className = "p odr-page";
      this.blanks[id].setAttribute("data-odr-blank", "");
    }
    return this.blanks[id];
  }

  /// Turns a rendered page's content in its frame, the page box swapping its
  /// sides for an odd turn. The content of a page that has not loaded turns
  /// once it has.
  private turn(page: HTMLElement, degrees: number) {
    const q = quarterTurns(degrees);
    const frame = frameOf(page);
    const framed = frame !== page;
    if (
      q === turnOf(page) &&
      (q === 0 || !framed || frame.style.transform !== "")
    ) {
      return;
    }
    if (!this.shapes.has(page)) {
      this.shapes.set(
        page,
        SHAPE.map((name) => page.style.getPropertyValue(name)),
      );
    }
    this.unturn(page, page);
    if (q === 0) {
      return;
    }
    const w = getComputedStyle(page).width;
    const h = getComputedStyle(page).height;
    if (q % 2 === 1) {
      this.shape(page, parseFloat(h), parseFloat(w));
    }
    page.setAttribute("data-odr-turn", String(q));
    if (!framed) {
      return;
    }
    turnBox(frame, q, w, h);
  }

  /// The document's pages as `arrangement` has them, once any op has run. A
  /// removed page is taken out of the document, so the viewport counts it out.
  layOut() {
    if (this.anchor === null && !this.owner.history.pending.some(isPageOp)) {
      return;
    }
    const all = this.sourcePages();
    if (all.length === 0) {
      return;
    }
    if (this.anchor === null) {
      const last = all[all.length - 1].element;
      this.anchor = document.createComment(" odr-pages ");
      last.parentNode!.insertBefore(this.anchor, last.nextSibling);
    }
    const parent = this.anchor.parentNode!;
    const slots = this.arrangement();
    const shown = this.elementsOf(slots);
    slots.forEach((slot, i) => {
      if (slot.blank === undefined) {
        this.turn(shown[i], slot.rotate);
      }
    });
    const key = JSON.stringify(slots);
    if (key === this.laidOut) {
      return;
    }
    this.laidOut = key;
    let next: ChildNode = this.anchor;
    for (let i = shown.length - 1; i >= 0; --i) {
      if (shown[i].nextSibling !== next || shown[i].parentNode !== parent) {
        parent.insertBefore(shown[i], next);
      }
      next = shown[i];
    }
    all
      .map((s) => s.element)
      .concat(Object.keys(this.blanks).map((id) => this.blanks[id]))
      .concat(this.owner.addedPages.elements())
      .forEach((element) => {
        if (element.parentNode && !shown.includes(element)) {
          element.remove();
        }
      });
    // a blank page takes the shape of the page before it, as the saved one
    // does, or of the first
    let model = shown.find(
      (element) => !element.hasAttribute("data-odr-blank"),
    )!;
    shown.forEach((element, i) => {
      if (!element.hasAttribute("data-odr-blank")) {
        model = element;
        return;
      }
      const size = sizeOf(model);
      if (quarterTurns(slots[i].rotate) % 2 === 1) {
        size.reverse();
      }
      this.shape(element, size[0], size[1]);
    });
    this.context.dispatch("odr-pages-change", null);
  }

  /// Records a page op, if the arrangement can take it. A page of the source
  /// always stays.
  arrange(op: PageChange): boolean {
    const slots = this.arrangement();
    if (!changes(slots.length, op)) {
      return false;
    }
    const first = op.op === "insert" ? op.index : op.pages[0];
    if (takesLast(slots, op)) {
      this.owner.events.refused("lastPage", first);
      return false;
    }
    // the arrangement names every page the document keeps, and this view does
    // not know them all
    if (this.context.root.hasAttribute("data-odr-partial")) {
      this.owner.events.refused("partialDocument", first);
      return false;
    }
    this.owner.history.add(
      Object.assign(op, {
        id: this.owner.history.newId(),
        type: "page" as const,
      }),
    );
    this.owner.redraw.redraw();
    this.owner.events.changed();
    return true;
  }
}
