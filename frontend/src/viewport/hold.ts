// The place the reader is at, held while the scale or the width changes.

import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

interface ViewportPoint {
  x: number;
  y: number;
}

/// A place in an element, its box the unit of `intoX` and `intoY`, and the
/// viewport coordinates it is held at. A null `x` holds only the other.
export interface Anchor {
  element: Element;
  x: number | null;
  y: number;
  /// Whether it was taken at the top of the page.
  top: boolean;
  intoX: number;
  intoY: number;
}

// `{x, y}`, or the `clientX`/`clientY` of a mouse or touch event.
export function point(
  value?: Partial<ViewportPoint & Pick<Touch, "clientX" | "clientY">> | null,
): ViewportPoint | null {
  if (!value) {
    return null;
  }
  const x = (value.x !== undefined ? value.x : value.clientX) as number;
  const y = (value.y !== undefined ? value.y : value.clientY) as number;
  return isFinite(x) && isFinite(y) ? { x, y } : null;
}

export class Hold extends Part<Viewport> {
  // The width the anchor below was taken at: a scroll arriving after the
  // viewport changed is the browser's doing, not the reader's.
  private width = 0;

  // Where the reader is, kept current: by the time a resize arrives the browser
  // has relaid out and moved the scroll.
  held: Anchor | null = null;

  // Our own scrolling, which must not be mistaken for the reader's.
  restoring = false;

  // While the browser may still move the page after a change of the scale.
  shifting = false;

  // Identifies the settling run below, so a newer one - or the reader - ends it.
  private settling = 0;

  // The element under @p point, and how far into it that point sits - a
  // fraction of the scroll height cannot stand in, the height scales too. Only
  // a given point pins x; the page column centres itself.
  anchor(point?: ViewportPoint | null): Anchor | null {
    const x = point
      ? point.x
      : Math.floor(document.documentElement.clientWidth / 2);
    const y = point ? point.y : 1;
    const element = document.elementFromPoint(x, y);
    if (!element) {
      return null;
    }
    const box = this.owner.boxes.boxOf(element);
    return {
      element,
      x: point ? x : null,
      y,
      top: !point && window.scrollY <= 0,
      intoX: box.width ? (x - box.left) / box.width : 0,
      intoY: box.height ? (y - box.top) / box.height : 0,
    };
  }

  readonly remember = () => {
    if (this.restoring) {
      return;
    }
    if (document.documentElement.clientWidth !== this.width) {
      // The viewport changed without a resize event. What is on screen is the
      // browser's guess, not the reader's position, so fit from here instead.
      this.resized();
      return;
    }
    this.held = this.anchor();
  };

  private restore(target: Anchor | null) {
    if (!target || !target.element.isConnected) {
      return;
    }
    const box = this.owner.boxes.boxOf(target.element);
    const deltaY = box.top + target.intoY * box.height - target.y;
    const deltaX =
      target.x === null ? 0 : box.left + target.intoX * box.width - target.x;
    if (deltaX || deltaY) {
      window.scrollBy(deltaX, deltaY);
    }
  }

  // The browser applies a scroll offset of its own a few frames later, so
  // @p target is re-asserted until it settles. It has none to apply at the
  // top, where the next scroll is a host's, restoring a place after the load.
  private settle(target: Anchor | null) {
    this.restoring = !!target && !target.top;
    this.shifting = true;
    this.restore(target);

    const token = ++this.settling;
    let frames = 30;
    const again = () => {
      if (token !== this.settling) {
        // A newer run - or the reader - owns the state below now.
        return;
      }
      if (frames-- <= 0) {
        this.restoring = false;
        this.shifting = false;
        this.remember();
        this.owner.seeker.settled();
        return;
      }
      if (this.restoring) {
        this.restore(target);
      }
      this.context.frame(again);
    };
    again();
  }

  /// Goes to @p target, and stays there until the page stands still.
  hold(target: Anchor) {
    this.held = target;
    this.settle(target);
  }

  apply(target: Anchor | null) {
    this.owner.fit.zoomBody(this.owner.fit.applied());

    this.settle(target);
    this.owner.pages.restateHeight();
    this.owner.fit.notify();
  }

  private readonly resized = () => {
    if (document.documentElement.clientWidth === this.width) {
      // Nothing that changes the scale: a height-only change, or a pinch,
      // where restoring would fight the reader.
      return;
    }

    const target = this.held;
    this.width = document.documentElement.clientWidth;

    if (this.owner.fit.pinned !== null || !this.owner.fit.measures) {
      // The scale does not follow the viewport; the reader's place still does.
      this.settle(target);
      return;
    }

    this.owner.fit.refit();
    this.apply(target);
  };

  taken() {
    ++this.settling;
    this.restoring = false;
    this.shifting = false;
  }

  startHold() {
    this.width = document.documentElement.clientWidth;
    this.owner.fit.startFit();
    this.remember();

    this.context.listen(window, "scroll", this.remember, { passive: true });
    this.context.listen(window, "resize", this.resized);
    if (window.visualViewport) {
      this.context.listen(window.visualViewport, "resize", this.resized);
    }
  }
}
