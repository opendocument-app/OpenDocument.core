// The pages on screen, and points on them.

import { unturned } from "./geometry.ts";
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
  return page.querySelector<HTMLElement>(":scope > .pc") || page;
}

/// Quarter turns clockwise `rotatePage` gave the page.
export function turnOf(page: HTMLElement): number {
  return Number(page.getAttribute("data-odr-turn")) || 0;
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
export function unturn(page: HTMLElement, p: Point): Point {
  const size = frameSize(page);
  return unturned(p, turnOf(page), size[0] * 0.75, size[1] * 0.75);
}

export function toBox(page: HTMLElement, x: number, y: number): Point {
  return unturn(page, toShown(page, x, y));
}

/// Page-box points to pdf user space, through the page's own inverse.
export function toUserSpace(page: HTMLElement, x: number, y: number): Point {
  const m = page.getAttribute("data-odr-space")!.split(",").map(Number);
  return [m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]];
}

export class PageBoxes extends Part<Annotations> {
  pages(): HTMLElement[] {
    return Array.from(this.context.findAll<HTMLElement>("[data-odr-space]"));
  }

  pageOf(index: number): HTMLElement | null {
    const all = this.pages();
    for (let i = 0; i < all.length; ++i) {
      if (+all[i].getAttribute("data-odr-page")! === index) {
        return all[i];
      }
    }
    return null;
  }

  pageAt(x: number, y: number): HTMLElement | null {
    const all = this.pages();
    for (let i = 0; i < all.length; ++i) {
      const rect = all[i].getBoundingClientRect();
      if (
        x >= rect.left &&
        x <= rect.right &&
        y >= rect.top &&
        y <= rect.bottom
      ) {
        return all[i];
      }
    }
    return null;
  }

  /// Any page that shows, for `layoutScale`.
  shownPage(): HTMLElement | undefined {
    return this.pages().filter((page) => page.offsetWidth > 0)[0];
  }

  /// What an event's point is scaled by to reach the space the rects report,
  /// which is the space `toBox` takes. A webkit view leaves the fit's zoom out
  /// of a rect while an event carries it; a chromium one reports both alike.
  /// Read once per event, not per sample: each call costs two layouts.
  layoutScale(page: HTMLElement | undefined): number {
    if (!page || !this.api.getViewportRect) {
      return 1;
    }
    const drawn = this.api.getViewportRect(page);
    const raw = page.getBoundingClientRect();
    return drawn && drawn.width && raw.width ? raw.width / drawn.width : 1;
  }
}
