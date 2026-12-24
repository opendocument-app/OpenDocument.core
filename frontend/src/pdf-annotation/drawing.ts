// The pen and the eraser.

import type { AnnotationColor } from "../../page-api";
import { touches } from "./geometry.ts";
import { isMark } from "./history.ts";
import { toBox } from "./page-boxes.ts";
import type { Entry, Point } from "./types.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

export class Drawing extends Part<Annotations> {
  private get live() {
    return this.owner.live;
  }

  inkTakes(event: PointerEvent): boolean {
    return (
      this.owner.tools.options.inkPointerTypes === null ||
      this.owner.tools.options.inkPointerTypes.includes(event.pointerType)
    );
  }

  startStroke(page: HTMLElement, p: Point, pointer: number) {
    this.live.stroke = {
      id: this.owner.history.newId(),
      page: +page.getAttribute("data-odr-page")!,
      type: "ink",
      strokes: [[p[0], p[1]]],
      color: this.owner.tools.color.slice() as AnnotationColor,
      width: this.owner.tools.width,
    };
    this.owner.history.add(this.live.stroke);
    this.live.pointer = pointer;
    this.live.data = `M ${p[0]} ${p[1]}`;
    this.live.node = this.owner.overlay.draw(this.live.stroke);
    page.setPointerCapture(pointer);
  }

  moveStroke(event: PointerEvent) {
    if (!this.live.stroke || event.pointerId !== this.live.pointer) {
      return;
    }
    const page = this.owner.pageBoxes.pageOf(this.live.stroke.page)!;
    const points = this.live.stroke.strokes[0];
    // a synthetic event coalesces none, and is its own sample
    let samples =
      typeof event.getCoalescedEvents === "function"
        ? event.getCoalescedEvents()
        : [];
    if (samples.length === 0) {
      samples = [event];
    }
    let appended = false;
    const scale = this.owner.pageBoxes.layoutScale(page);
    for (const sample of samples) {
      const p = toBox(page, sample.clientX * scale, sample.clientY * scale);
      // drop the sub-point jitter a pointer emits while nearly still
      if (
        Math.abs(p[0] - points[points.length - 2]) +
          Math.abs(p[1] - points[points.length - 1]) <
        0.5
      ) {
        continue;
      }
      points.push(p[0], p[1]);
      this.live.data += ` L ${p[0]} ${p[1]}`;
      appended = true;
    }
    if (appended) {
      this.live.scheduleFlush();
    }
  }

  endStroke(event: PointerEvent) {
    if (!this.live.stroke) {
      return;
    }
    if (event.type === "pointerup") {
      this.moveStroke(event);
    }
    const points = this.live.stroke.strokes[0];
    if (points.length < 4) {
      // a tap with no drag leaves a dot, which is a legitimate mark
      points.push(points[0], points[1]);
      this.live.data += ` L ${points[0]} ${points[1]}`;
    }
    this.live.flushStroke();
    this.live.stroke = null;
    this.live.node = null;
    this.live.pointer = null;
    this.owner.events.changed();
  }

  startErasing(page: HTMLElement, p: Point, pointer: number) {
    this.live.erasing = {
      page,
      pointer,
      at: p,
      saved: this.owner.overlay.savedMarks(page),
      erased: false,
    };
    this.eraseTo(p);
    page.setPointerCapture(pointer);
  }

  moveEraser(event: PointerEvent) {
    const page = this.live.erasing!.page;
    const scale = this.owner.pageBoxes.layoutScale(page);
    this.eraseTo(toBox(page, event.clientX * scale, event.clientY * scale));
  }

  endErasing(event: PointerEvent) {
    if (event.type === "pointerup") {
      this.moveEraser(event);
    }
    this.live.erasing = null;
    this.owner.events.changed();
  }

  /// Takes every mark between the eraser's last point and @p to, whole, the
  /// file's too; a gesture is one step of the history however many it takes.
  private eraseTo(to: Point) {
    const reach = this.owner.tools.options.eraserWidth / 2;
    const from = this.live.erasing!.at;
    const index = +this.live.erasing!.page.getAttribute("data-odr-page")!;
    this.live.erasing!.at = to;
    let left: Entry[] = this.owner.history.pending.filter(
      (a) => !isMark(a) || a.page !== index || !touches(a, from, to, reach),
    );
    const taken = this.live.erasing!.saved.filter((a) =>
      touches(a, from, to, reach),
    );
    if (
      left.length === this.owner.history.pending.length &&
      taken.length === 0
    ) {
      return;
    }
    this.live.erasing!.saved = this.live.erasing!.saved.filter(
      (a) => !taken.includes(a),
    );
    left = left.concat(taken.map(this.owner.history.erasure));
    if (this.live.erasing!.erased) {
      this.owner.history.amend(left);
    } else {
      this.owner.history.commit(left);
      this.live.erasing!.erased = true;
    }
    this.owner.redraw.redraw();
  }
}
