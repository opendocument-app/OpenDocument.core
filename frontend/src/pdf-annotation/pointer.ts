// The pointer gestures and the selection, handed to the armed tool.

import {
  endErasing,
  endStroke,
  inkTakes,
  moveEraser,
  moveStroke,
  startErasing,
  startStroke,
} from "./drawing.ts";
import { live, livePointer } from "./live.ts";
import { layoutScale, pageAt, shownPage, toBox } from "./page-boxes.ts";
import { markSelection } from "./selection.ts";
import {
  adjust,
  endAdjusting,
  endStamp,
  moveStamp,
  selectAt,
  startAdjusting,
  startStamp,
} from "./stamps.ts";
import { color, options, takesPointer, tool } from "./tools.ts";

let pointerDown = false;
let settle = 0;
// where a pointer went down with no tool armed: `{pointer, x, y}`
let tap: { pointer: number; x: number; y: number } | null = null;

/// A link would take a dragged selection's end to the page's end.
let dragging = false;
let handles = false;

/// A drag fires `selectionchange` on every character it covers, so the mark
/// waits for the gesture that makes it to end rather than taking the first
/// character and tearing the selection out from under the pointer.
function scheduleMark() {
  if (!options.markOnSelection || !tool || takesPointer(tool) || pointerDown) {
    return;
  }
  window.clearTimeout(settle);
  settle = window.setTimeout(() => {
    markSelection(tool, color, false);
  }, 50);
}

function updateSelecting() {
  const selection = window.getSelection();
  document.documentElement.classList.toggle(
    "odr-selecting",
    dragging || (handles && selection !== null && !selection.isCollapsed),
  );
}

export function onPointerDown(event: PointerEvent) {
  // another pointer cannot take over a stroke; the same one going down again
  // lost its pointerup and starts afresh
  if (livePointer() !== null && event.pointerId !== livePointer()) {
    return;
  }
  if (event.button === 0 && startAdjusting(event)) {
    return;
  }
  tap =
    tool === null && event.button === 0
      ? { pointer: event.pointerId, x: event.clientX, y: event.clientY }
      : null;
  pointerDown = true;
  // a new gesture supersedes a mark the previous one had queued
  window.clearTimeout(settle);
  const target = event.target as Element;
  dragging = !(target.closest && target.closest(".lk"));
  // handles move without pointer events
  handles = event.pointerType !== "mouse";
  updateSelecting();
  if (tool === "stamp" && event.button === 0) {
    startStamp(event);
    return;
  }
  if (
    (tool !== "ink" && tool !== "eraser") ||
    event.button !== 0 ||
    !inkTakes(event)
  ) {
    return;
  }
  const scale = layoutScale(shownPage());
  const x = event.clientX * scale;
  const y = event.clientY * scale;
  const page = pageAt(x, y);
  if (!page) {
    return;
  }
  event.preventDefault();
  const p = toBox(page, x, y);
  if (tool === "eraser") {
    startErasing(page, p, event.pointerId);
    return;
  }
  startStroke(page, p, event.pointerId);
}

export function onPointerMove(event: PointerEvent) {
  if (live.placing && event.pointerId === live.placing.pointer) {
    moveStamp(event);
    return;
  }
  if (live.adjusting && event.pointerId === live.adjusting.pointer) {
    adjust(event);
    return;
  }
  if (live.erasing && event.pointerId === live.erasing.pointer) {
    moveEraser(event);
    return;
  }
  moveStroke(event);
}

export function onPointerUp(event: PointerEvent) {
  if (livePointer() !== null && event.pointerId !== livePointer()) {
    return;
  }
  if (live.adjusting) {
    endAdjusting(event);
    return;
  }
  if (
    tap &&
    event.type === "pointerup" &&
    event.pointerId === tap.pointer &&
    Math.hypot(event.clientX - tap.x, event.clientY - tap.y) <= 5
  ) {
    selectAt(event);
  }
  pointerDown = false;
  dragging = false;
  updateSelecting();
  scheduleMark();
  if (live.placing) {
    endStamp(event);
    return;
  }
  if (live.erasing) {
    endErasing(event);
    return;
  }
  endStroke(event);
}

export function onSelectionChange() {
  updateSelecting();
  scheduleMark();
}
