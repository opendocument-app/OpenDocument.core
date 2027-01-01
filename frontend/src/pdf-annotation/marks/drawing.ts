// The pen and the eraser.

import { samplesOf } from "../../dom.ts";
import type { AnnotationColor } from "../../../page-api";
import { touches } from "../geometry.ts";
import { isMark } from "../history.ts";
import { toBox } from "../page-boxes.ts";
import type { Entry, PendingInk, Point, SavedMark } from "../types.ts";
import { Part } from "../../lifecycle.ts";
import type { Annotations } from "../annotations.ts";

interface Erasing {
  page: HTMLElement;
  at: Point;
  /// The file's marks it has not taken.
  saved: SavedMark[];
  /// Whether it took any mark yet.
  erased: boolean;
}

export class Drawing extends Part<Annotations> {
  private get gesture() {
    return this.owner.gesture;
  }

  private get history() {
    return this.owner.history;
  }

  inkTakes(event: PointerEvent): boolean {
    const types = this.owner.tools.options.inkPointerTypes;
    return types === null || types.includes(event.pointerType);
  }

  startStroke(page: HTMLElement, event: PointerEvent) {
    const p = this.owner.pageBoxes.pointOn(page, event);
    const stroke: PendingInk = {
      id: this.history.newId(),
      page: +page.getAttribute("data-odr-page")!,
      type: "ink",
      strokes: [[p[0], p[1]]],
      color: this.owner.tools.color.slice() as AnnotationColor,
      width: this.owner.tools.width,
    };
    const points = stroke.strokes[0];
    this.owner.overlay.draw(stroke);
    this.gesture.start({
      page,
      pointer: event.pointerId,
      node: () => this.owner.overlay.nodeOf(stroke),
      move: (move) => this.moveStroke(page, points, move),
      end: () => this.endStroke(points),
    });
    this.gesture.data = `M ${p[0]} ${p[1]}`;
    this.history.add(stroke);
  }

  private moveStroke(page: HTMLElement, points: number[], event: PointerEvent) {
    let appended = false;
    const scale = this.owner.pageBoxes.layoutScale(page);
    for (const sample of samplesOf(event)) {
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
      this.gesture.data += ` L ${p[0]} ${p[1]}`;
      appended = true;
    }
    if (appended) {
      this.gesture.scheduleFlush();
    }
  }

  /// A cancelled stroke stays as far as it got.
  private endStroke(points: number[]) {
    if (points.length < 4) {
      // a tap with no drag leaves a dot, which is a legitimate mark
      points.push(points[0], points[1]);
      this.gesture.data += ` L ${points[0]} ${points[1]}`;
    }
    this.gesture.flush();
    this.owner.events.changed();
  }

  startErasing(page: HTMLElement, event: PointerEvent) {
    const erasing: Erasing = {
      page,
      at: this.owner.pageBoxes.pointOn(page, event),
      saved: this.owner.overlay.savedMarks(page),
      erased: false,
    };
    this.gesture.start({
      page,
      pointer: event.pointerId,
      node: () => null,
      move: (move) =>
        this.eraseTo(erasing, this.owner.pageBoxes.pointOn(page, move)),
      end: () => this.owner.events.changed(),
    });
    this.eraseTo(erasing, erasing.at);
  }

  /// Takes every mark between the eraser's last point and @p to, whole, the
  /// file's too; a gesture is one step of the history however many it takes.
  private eraseTo(erasing: Erasing, to: Point) {
    const reach = this.owner.tools.options.eraserWidth / 2;
    const from = erasing.at;
    const index = +erasing.page.getAttribute("data-odr-page")!;
    erasing.at = to;
    const pending = this.history.pending;
    const left: Entry[] = pending.filter(
      (a) => !isMark(a) || a.page !== index || !touches(a, from, to, reach),
    );
    const taken = erasing.saved.filter((a) => touches(a, from, to, reach));
    if (left.length === pending.length && taken.length === 0) {
      return;
    }
    erasing.saved = erasing.saved.filter((a) => !taken.includes(a));
    const next = left.concat(taken.map(this.history.erasure));
    if (erasing.erased) {
      this.history.amend(next);
    } else {
      this.history.commit(next);
      erasing.erased = true;
    }
    this.owner.overlay.redraw();
  }
}
