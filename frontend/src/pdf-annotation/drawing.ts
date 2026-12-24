// The pen and the eraser.

import type { AnnotationColor } from "../../page-api";
import { touches } from "./geometry.ts";
import { isMark } from "./history.ts";
import { toBox } from "./page-boxes.ts";
import type { Entry, Point } from "./types.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

export class Drawing extends Part<Annotations> {
  inkTakes(event: PointerEvent): boolean {
    return (
      this.owner.tools.options.inkPointerTypes === null ||
      this.owner.tools.options.inkPointerTypes.indexOf(event.pointerType) !== -1
    );
  }

  startStroke(page: HTMLElement, p: Point, pointer: number) {
    this.owner.live.stroke = {
      id: this.owner.history.newId(),
      page: +page.getAttribute("data-odr-page")!,
      type: "ink",
      strokes: [[p[0], p[1]]],
      color: this.owner.tools.color.slice() as AnnotationColor,
      width: this.owner.tools.width,
    };
    this.owner.history.add(this.owner.live.stroke);
    this.owner.live.pointer = pointer;
    this.owner.live.data = `M ${p[0]} ${p[1]}`;
    this.owner.live.node = this.owner.overlay.draw(this.owner.live.stroke);
    page.setPointerCapture(pointer);
  }

  moveStroke(event: PointerEvent) {
    if (
      !this.owner.live.stroke ||
      event.pointerId !== this.owner.live.pointer
    ) {
      return;
    }
    const page = this.owner.pageBoxes.pageOf(this.owner.live.stroke.page)!;
    const points = this.owner.live.stroke.strokes[0];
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
      this.owner.live.data += ` L ${p[0]} ${p[1]}`;
      appended = true;
    }
    if (appended) {
      this.owner.live.scheduleFlush();
    }
  }

  endStroke(event: PointerEvent) {
    if (!this.owner.live.stroke) {
      return;
    }
    if (event.type === "pointerup") {
      this.moveStroke(event);
    }
    const points = this.owner.live.stroke.strokes[0];
    if (points.length < 4) {
      // a tap with no drag leaves a dot, which is a legitimate mark
      points.push(points[0], points[1]);
      this.owner.live.data += ` L ${points[0]} ${points[1]}`;
    }
    this.owner.live.flushStroke();
    this.owner.live.stroke = null;
    this.owner.live.node = null;
    this.owner.live.pointer = null;
    this.owner.events.changed();
  }

  startErasing(page: HTMLElement, p: Point, pointer: number) {
    this.owner.live.erasing = {
      page,
      pointer: pointer,
      at: p,
      saved: this.owner.overlay.savedMarks(page),
      erased: false,
    };
    this.eraseTo(p);
    page.setPointerCapture(pointer);
  }

  moveEraser(event: PointerEvent) {
    const page = this.owner.live.erasing!.page;
    const scale = this.owner.pageBoxes.layoutScale(page);
    this.eraseTo(toBox(page, event.clientX * scale, event.clientY * scale));
  }

  endErasing(event: PointerEvent) {
    if (event.type === "pointerup") {
      this.moveEraser(event);
    }
    this.owner.live.erasing = null;
    this.owner.events.changed();
  }

  /// Takes every mark between the eraser's last point and @p to, whole, the
  /// file's too; a gesture is one step of the history however many it takes.
  private eraseTo(to: Point) {
    const reach = this.owner.tools.options.eraserWidth / 2;
    const from = this.owner.live.erasing!.at;
    const index = +this.owner.live.erasing!.page.getAttribute("data-odr-page")!;
    this.owner.live.erasing!.at = to;
    let left: Entry[] = this.owner.history.pending.filter(
      (a) => !isMark(a) || a.page !== index || !touches(a, from, to, reach),
    );
    const taken = this.owner.live.erasing!.saved.filter((a) =>
      touches(a, from, to, reach),
    );
    if (
      left.length === this.owner.history.pending.length &&
      taken.length === 0
    ) {
      return;
    }
    this.owner.live.erasing!.saved = this.owner.live.erasing!.saved.filter(
      (a) => taken.indexOf(a) === -1,
    );
    left = left.concat(taken.map(this.owner.history.erasure));
    if (this.owner.live.erasing!.erased) {
      this.owner.history.amend(left);
    } else {
      this.owner.history.commit(left);
      this.owner.live.erasing!.erased = true;
    }
    this.owner.redraw.redraw();
  }
}
