// The place the reader is at, held while the scale or the width changes.

import { boxOf } from "./boxes.ts";
import { root } from "./dom.ts";
import {
  applied,
  measures,
  notify,
  pinned,
  refit,
  startFit,
  zoomBody,
} from "./fit.ts";
import { restateHeight } from "./pages.ts";
import { settled } from "./seek.ts";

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

// The width the anchor below was taken at: a scroll arriving after the
// viewport changed is the browser's doing, not the reader's.
let width = 0;
// Where the reader is, kept current: by the time a resize arrives the browser
// has relaid out and moved the scroll.
export let held: Anchor | null = null;
// Our own scrolling, which must not be mistaken for the reader's.
export let restoring = false;
// While the browser may still move the page after a change of the scale.
export let shifting = false;
// Identifies the settling run below, so a newer one - or the reader - ends it.
let settling = 0;

// The element under @p point, and how far into it that point sits - a
// fraction of the scroll height cannot stand in, the height scales too. Only
// a given point pins x; the page column centres itself.
export function anchor(point?: ViewportPoint | null): Anchor | null {
  const x = point ? point.x : Math.floor(root.clientWidth / 2);
  const y = point ? point.y : 1;
  const element = document.elementFromPoint(x, y);
  if (!element) {
    return null;
  }
  const box = boxOf(element);
  return {
    element,
    x: point ? x : null,
    y,
    top: !point && window.scrollY <= 0,
    intoX: box.width ? (x - box.left) / box.width : 0,
    intoY: box.height ? (y - box.top) / box.height : 0,
  };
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

export function remember() {
  if (restoring) {
    return;
  }
  if (root.clientWidth !== width) {
    // The viewport changed without a resize event. What is on screen is the
    // browser's guess, not the reader's position, so fit from here instead.
    resized();
    return;
  }
  held = anchor();
}

function restore(target: Anchor | null) {
  if (!target || !target.element.isConnected) {
    return;
  }
  const box = boxOf(target.element);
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
function settle(target: Anchor | null) {
  restoring = !!target && !target.top;
  shifting = true;
  restore(target);

  const token = ++settling;
  let frames = 30;
  (function again() {
    if (token !== settling) {
      // A newer run - or the reader - owns the state below now.
      return;
    }
    if (frames-- <= 0) {
      restoring = false;
      shifting = false;
      remember();
      settled();
      return;
    }
    if (restoring) {
      restore(target);
    }
    requestAnimationFrame(again);
  })();
}

/// Goes to @p target, and stays there until the page stands still.
export function hold(target: Anchor) {
  held = target;
  settle(target);
}

export function apply(target: Anchor | null) {
  zoomBody(applied());

  settle(target);
  restateHeight();
  notify();
}

function resized() {
  if (root.clientWidth === width) {
    // Nothing that changes the scale: a height-only change, or a pinch,
    // where restoring would fight the reader.
    return;
  }

  const target = held;
  width = root.clientWidth;

  if (pinned !== null || !measures) {
    // The scale does not follow the viewport; the reader's place still does.
    settle(target);
    return;
  }

  refit();
  apply(target);
}

export function taken() {
  ++settling;
  restoring = false;
  shifting = false;
}

export function startHold() {
  width = root.clientWidth;
  startFit();
  remember();

  window.addEventListener("scroll", remember, { passive: true });
  window.addEventListener("resize", resized);
  if (window.visualViewport) {
    window.visualViewport.addEventListener("resize", resized);
  }
}
