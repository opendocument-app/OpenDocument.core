// The pages on screen, and points on them.

import { viewportRect } from "../dom.ts";
import { turnTransform, unturned } from "./geometry.ts";
import type { Point, Size } from "./types.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

/// The layout size of @p element, read off its style where `single` hides
/// it.
export function sizeOf(element: HTMLElement): Size {
  if (element.offsetWidth > 0) {
    return [element.offsetWidth, element.offsetHeight];
  }
  const style = getComputedStyle(element);
  return [parseFloat(style.width) || 0, parseFloat(style.height) || 0];
}

/// What a page's content and overlays sit in, which `rotatePage` turns.
export function frameOf(page: HTMLElement): HTMLElement {
  return page.querySelector<HTMLElement>(":scope > .pc") ?? page;
}

/// Quarter turns clockwise `rotatePage` gave the page.
export function turnOf(page: HTMLElement): number {
  return Number(page.getAttribute("data-odr-turn")) || 0;
}

/// Turns @p element, @p width by @p height, about the corner of its page.
export function turnBox(
  element: HTMLElement | SVGElement,
  q: number,
  width: string,
  height: string,
) {
  const style = element.style;
  style.width = q === 0 ? "" : width;
  style.height = q === 0 ? "" : height;
  style.transformOrigin = q === 0 ? "" : "0 0";
  style.transform = turnTransform(q, width, height);
}

/// The size of a page's content before any turn.
export function frameSize(page: HTMLElement): Size {
  const frame = frameOf(page);
  if (turnOf(page) !== 0 && frame !== page) {
    return sizeOf(frame);
  }
  const size = sizeOf(page);
  // one that has not loaded has only its box, whose sides a turn swaps
  return turnOf(page) % 2 === 1 ? (size.reverse() as Size) : size;
}

/// A layout point to page-box points of the page as shown. The page box is
/// laid out in inches, so its own layout width in css pixels gives the
/// scale a zoom transform is applied on top of.
export function toShown(page: HTMLElement, x: number, y: number): Point {
  const rect = page.getBoundingClientRect();
  const zoom = page.offsetWidth ? rect.width / page.offsetWidth : 1;
  return [((x - rect.left) / zoom) * 0.75, ((y - rect.top) / zoom) * 0.75];
}

/// Page-box points of the page as shown to those of the page as rendered
/// (y-down, the unit the overlay draws in), undoing a turn made here.
export function pointUnturned(page: HTMLElement, p: Point): Point {
  const size = frameSize(page);
  return unturned(p, turnOf(page), size[0] * 0.75, size[1] * 0.75);
}

export function toBox(page: HTMLElement, x: number, y: number): Point {
  return pointUnturned(page, toShown(page, x, y));
}

/// Page-box points to pdf user space, through the page's own inverse.
export function toUserSpace(page: HTMLElement, x: number, y: number): Point {
  const m = page.getAttribute("data-odr-space")!.split(",").map(Number);
  return [m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]];
}

export class PageBoxes extends Part<Annotations> {
  pages(): HTMLElement[] {
    return this.context.findAll<HTMLElement>("[data-odr-space]");
  }

  pageOf(index: number): HTMLElement | null {
    return (
      this.pages().find(
        (page) => +page.getAttribute("data-odr-page")! === index,
      ) ?? null
    );
  }

  pageAt(x: number, y: number): HTMLElement | null {
    return (
      this.pages().find((page) => {
        const rect = page.getBoundingClientRect();
        return (
          x >= rect.left && x <= rect.right && y >= rect.top && y <= rect.bottom
        );
      }) ?? null
    );
  }

  /// The page @p event is on, null beside every page.
  pageUnder(event: PointerEvent): HTMLElement | null {
    // any page that shows has the scale of all
    const scale = this.layoutScale(
      this.pages().find((page) => page.offsetWidth > 0),
    );
    return this.pageAt(event.clientX * scale, event.clientY * scale);
  }

  /// Where @p event is on @p page as rendered, or as @p shown.
  pointOn(page: HTMLElement, event: PointerEvent, shown = false): Point {
    const scale = this.layoutScale(page);
    const x = event.clientX * scale;
    const y = event.clientY * scale;
    return shown ? toShown(page, x, y) : toBox(page, x, y);
  }

  /// What an event's point is scaled by to reach the space the rects report,
  /// which is the space `toBox` takes. A webkit view leaves the fit's zoom out
  /// of a rect while an event carries it; a chromium one reports both alike.
  /// Read once per event, not per sample: each call costs two layouts.
  layoutScale(page: HTMLElement | undefined): number {
    if (!page) {
      return 1;
    }
    const drawn = viewportRect(this.api, page);
    const raw = page.getBoundingClientRect();
    return drawn.width && raw.width ? raw.width / drawn.width : 1;
  }
}
