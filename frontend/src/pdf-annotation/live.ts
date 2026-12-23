// The gesture under way and the mark it draws.

import type { Adjusting, Erasing, PendingInk, Placing } from "./types.ts";

interface Live {
  stroke: PendingInk | null;
  /// Of `stroke`; the other gestures have their own.
  pointer: number | null;
  // a stamp being placed, which is pending once the gesture ends
  placing: Placing | null;
  // the eraser going over a page, `saved` the file's marks it has not taken
  erasing: Erasing | null;
  // the selected stamp under a drag, `strokes` where the drag has them, null
  // before it moves
  adjusting: Adjusting | null;
  /// What draws the mark, and the path it gets with the next frame.
  node: SVGPathElement | null;
  data: string;
}

export const live: Live = {
  stroke: null,
  pointer: null,
  placing: null,
  erasing: null,
  adjusting: null,
  node: null,
  data: "",
};

let strokeFrame = 0;

export function livePointer(): number | null {
  const gesture = live.placing || live.erasing || live.adjusting;
  return live.stroke ? live.pointer : gesture ? gesture.pointer : null;
}

/// One dom write per frame; a pen reports faster than the page paints.
export function flushStroke() {
  strokeFrame = 0;
  if (live.node) {
    live.node.setAttribute("d", live.data);
  }
}

export function scheduleFlush() {
  if (!strokeFrame) {
    strokeFrame = window.requestAnimationFrame(flushStroke);
  }
}
