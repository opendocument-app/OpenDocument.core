// The pen and the eraser.

import type { AnnotationColor } from "../../page-api";
import { changed } from "./events.ts";
import { touches } from "./geometry.ts";
import {
  add,
  amend,
  commit,
  erasure,
  isMark,
  newId,
  pending,
} from "./history.ts";
import { flushStroke, live, scheduleFlush } from "./live.ts";
import { draw, savedMarks } from "./overlay.ts";
import { layoutScale, pageOf, toBox } from "./page-boxes.ts";
import { redraw } from "./redraw.ts";
import { color, options, width } from "./tools.ts";
import type { Entry, Point } from "./types.ts";

export function inkTakes(event: PointerEvent): boolean {
  return (
    options.inkPointerTypes === null ||
    options.inkPointerTypes.indexOf(event.pointerType) !== -1
  );
}

export function startStroke(page: HTMLElement, p: Point, pointer: number) {
  live.stroke = {
    id: newId(),
    page: +page.getAttribute("data-odr-page")!,
    type: "ink",
    strokes: [[p[0], p[1]]],
    color: color.slice() as AnnotationColor,
    width,
  };
  add(live.stroke);
  live.pointer = pointer;
  live.data = `M ${p[0]} ${p[1]}`;
  live.node = draw(live.stroke);
  page.setPointerCapture(pointer);
}

export function moveStroke(event: PointerEvent) {
  if (!live.stroke || event.pointerId !== live.pointer) {
    return;
  }
  const page = pageOf(live.stroke.page)!;
  const points = live.stroke.strokes[0];
  // a synthetic event coalesces none, and is its own sample
  let samples =
    typeof event.getCoalescedEvents === "function"
      ? event.getCoalescedEvents()
      : [];
  if (samples.length === 0) {
    samples = [event];
  }
  let appended = false;
  const scale = layoutScale(page);
  for (let i = 0; i < samples.length; ++i) {
    const p = toBox(
      page,
      samples[i].clientX * scale,
      samples[i].clientY * scale,
    );
    // drop the sub-point jitter a pointer emits while nearly still
    if (
      Math.abs(p[0] - points[points.length - 2]) +
        Math.abs(p[1] - points[points.length - 1]) <
      0.5
    ) {
      continue;
    }
    points.push(p[0], p[1]);
    live.data += ` L ${p[0]} ${p[1]}`;
    appended = true;
  }
  if (appended) {
    scheduleFlush();
  }
}

export function endStroke(event: PointerEvent) {
  if (!live.stroke) {
    return;
  }
  if (event.type === "pointerup") {
    moveStroke(event);
  }
  const points = live.stroke.strokes[0];
  if (points.length < 4) {
    // a tap with no drag leaves a dot, which is a legitimate mark
    points.push(points[0], points[1]);
    live.data += ` L ${points[0]} ${points[1]}`;
  }
  flushStroke();
  live.stroke = null;
  live.node = null;
  live.pointer = null;
  changed();
}

export function startErasing(page: HTMLElement, p: Point, pointer: number) {
  live.erasing = {
    page,
    pointer: pointer,
    at: p,
    saved: savedMarks(page),
    erased: false,
  };
  eraseTo(p);
  page.setPointerCapture(pointer);
}

export function moveEraser(event: PointerEvent) {
  const page = live.erasing!.page;
  const scale = layoutScale(page);
  eraseTo(toBox(page, event.clientX * scale, event.clientY * scale));
}

export function endErasing(event: PointerEvent) {
  if (event.type === "pointerup") {
    moveEraser(event);
  }
  live.erasing = null;
  changed();
}

/// Takes every mark between the eraser's last point and @p to, whole, the
/// file's too; a gesture is one step of the history however many it takes.
function eraseTo(to: Point) {
  const reach = options.eraserWidth / 2;
  const from = live.erasing!.at;
  const index = +live.erasing!.page.getAttribute("data-odr-page")!;
  live.erasing!.at = to;
  let left: Entry[] = pending.filter(
    (a) => !isMark(a) || a.page !== index || !touches(a, from, to, reach),
  );
  const taken = live.erasing!.saved.filter((a) => touches(a, from, to, reach));
  if (left.length === pending.length && taken.length === 0) {
    return;
  }
  live.erasing!.saved = live.erasing!.saved.filter(
    (a) => taken.indexOf(a) === -1,
  );
  left = left.concat(taken.map(erasure));
  if (live.erasing!.erased) {
    amend(left);
  } else {
    commit(left);
    live.erasing!.erased = true;
  }
  redraw();
}
