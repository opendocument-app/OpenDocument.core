// Placing a stamp, selecting a placed one by a tap, and dragging it by its
// handles.

import type { AnnotationColor } from "../../page-api";
import { changed } from "./events.ts";
import { extentOf } from "./geometry.ts";
import {
  grips,
  keepSelected,
  placeHandles,
  select,
  selectedMark,
} from "./handles.ts";
import { add, commit, erasure, newId, pending } from "./history.ts";
import { flushStroke, live, scheduleFlush } from "./live.ts";
import { draw, drawInPlace, nodeOf, savedMarks } from "./overlay.ts";
import {
  frameSize,
  layoutScale,
  pageAt,
  pageOf,
  shownPage,
  toBox,
  toShown,
  unturn,
} from "./page-boxes.ts";
import { inkPath } from "./paths.ts";
import { redraw } from "./redraw.ts";
import { adjusted, adjustment, placement } from "./stamp-shape.ts";
import { arm, color, options, stamp, width } from "./tools.ts";
import type { Entry, PendingInk, Point, SavedMark } from "./types.ts";

/// The stamp's strokes in page-box points, upright on the page as shown.
function stampStrokes(page: HTMLElement, from: Point, to: Point): number[][] {
  const at = placement(
    stamp!,
    from,
    to,
    [page.offsetWidth * 0.75, page.offsetHeight * 0.75],
    options.stampWidth,
  );
  return stamp!.strokes.map((s) => {
    const out: number[] = [];
    for (let i = 0; i < s.length; i += 2) {
      const p = unturn(page, [
        at.x + s[i] * at.scale,
        at.y + s[i + 1] * at.scale,
      ]);
      out.push(p[0], p[1]);
    }
    return out;
  });
}

export function startStamp(event: PointerEvent) {
  const scale = layoutScale(shownPage());
  const page = pageAt(event.clientX * scale, event.clientY * scale);
  if (!page) {
    return;
  }
  event.preventDefault();
  if (live.placing) {
    // its pointerup was lost
    add(live.placing.annotation);
  }
  const from = toShown(page, event.clientX * scale, event.clientY * scale);
  const annotation: PendingInk = {
    id: newId(),
    page: +page.getAttribute("data-odr-page")!,
    type: "ink",
    stamp: true,
    strokes: stampStrokes(page, from, from),
    color: color.slice() as AnnotationColor,
    width,
  };
  live.placing = {
    annotation,
    page,
    from,
    pointer: event.pointerId,
  };
  live.node = draw(annotation);
  page.setPointerCapture(event.pointerId);
}

export function moveStamp(event: PointerEvent) {
  const scale = layoutScale(live.placing!.page);
  const to = toShown(
    live.placing!.page,
    event.clientX * scale,
    event.clientY * scale,
  );
  live.placing!.annotation.strokes = stampStrokes(
    live.placing!.page,
    live.placing!.from,
    to,
  );
  live.data = inkPath(live.placing!.annotation.strokes);
  scheduleFlush();
}

/// A cancelled gesture places nothing and keeps what redo would bring back;
/// a placed stamp disarms the tool.
export function endStamp(event: PointerEvent) {
  const annotation = live.placing!.annotation;
  if (event.type === "pointerup") {
    moveStamp(event);
    flushStroke();
  }
  live.placing = null;
  live.node = null;
  if (event.type !== "pointerup") {
    redraw();
    return;
  }
  add(annotation);
  // first, since a host may arm another tool as it hears of this one going
  select(annotation.id);
  arm(null);
  changed();
}

/// Selects the topmost stamp a tap is on, or none.
export function selectAt(event: PointerEvent) {
  const scale = layoutScale(shownPage());
  const page = pageAt(event.clientX * scale, event.clientY * scale);
  const p = page && toBox(page, event.clientX * scale, event.clientY * scale);
  const marks: (SavedMark | Entry)[] = page
    ? [...savedMarks(page), ...pending]
    : [];
  const hit = marks.filter((a) => {
    if (
      a.type !== "ink" ||
      !a.stamp ||
      a.page !== +page!.getAttribute("data-odr-page")!
    ) {
      return false;
    }
    const box = extentOf(a.strokes);
    // a line has no height of its own to hit
    return (
      p![0] >= box[0] - 6 &&
      p![0] <= box[2] + 6 &&
      p![1] >= box[1] - 6 &&
      p![1] <= box[3] + 6
    );
  });
  select(hit.length > 0 ? hit[hit.length - 1].id : null);
}

/// Takes hold of the selected stamp where @p event is on its grips.
export function startAdjusting(event: PointerEvent): boolean {
  if (!grips || !grips.contains(event.target as Node)) {
    return false;
  }
  const mark = selectedMark()!;
  const page = pageOf(mark.page)!;
  const scale = layoutScale(page);
  event.preventDefault();
  live.adjusting = {
    mark,
    strokes: null,
    page,
    pointer: event.pointerId,
    corner: (event.target as Element).getAttribute("data-odr-corner"),
    from: toBox(page, event.clientX * scale, event.clientY * scale),
  };
  live.node = nodeOf(mark);
  page.setPointerCapture(event.pointerId);
  return true;
}

/// Moves the stamp with the pointer, or sizes it from the corner opposite
/// the one held.
export function adjust(event: PointerEvent) {
  const scale = layoutScale(live.adjusting!.page);
  const p = toBox(
    live.adjusting!.page,
    event.clientX * scale,
    event.clientY * scale,
  );
  const size = frameSize(live.adjusting!.page).map((length) => length * 0.75);
  const box = extentOf(live.adjusting!.mark.strokes);
  const by = [p[0] - live.adjusting!.from[0], p[1] - live.adjusting!.from[1]];
  if (live.adjusting!.strokes === null && by[0] === 0 && by[1] === 0) {
    return;
  }
  const change = adjustment(box, size, by, live.adjusting!.corner);
  if (change === null) {
    return;
  }
  if (live.adjusting!.strokes === null && live.adjusting!.mark.saved) {
    live.node = drawInPlace(live.adjusting!.mark);
  }
  live.adjusting!.strokes = adjusted(live.adjusting!.mark.strokes, change);
  live.data = inkPath(live.adjusting!.strokes);
  scheduleFlush();
  if (grips) {
    placeHandles(live.adjusting!.page, live.adjusting!.strokes);
  }
}

/// One drag is one step of the history; a cancelled one is none.
export function endAdjusting(event: PointerEvent) {
  if (event.type === "pointerup") {
    adjust(event);
  }
  const mark = live.adjusting!.mark;
  const strokes = live.adjusting!.strokes;
  live.adjusting = null;
  live.node = null;
  if (event.type === "pointerup" && strokes !== null) {
    const moved = Object.assign({}, mark, { strokes }) as PendingInk;
    if (mark.saved) {
      delete moved.saved;
      moved.id = newId();
      commit(pending.concat([erasure(mark), moved]));
      keepSelected(moved.id);
    } else if (pending.indexOf(mark as PendingInk) !== -1) {
      commit(pending.map((a) => (a === mark ? moved : a)));
    }
  }
  redraw();
  changed();
}
