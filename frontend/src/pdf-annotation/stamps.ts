// Placing a stamp, selecting a placed one by a tap, and dragging it by its
// handles.

import type { AnnotationColor } from "../../page-api";
import { extentOf } from "./geometry.ts";
import { frameSize, toBox, toShown, unturn } from "./page-boxes.ts";
import { inkPath } from "./paths.ts";
import { adjusted, adjustment, placement } from "./stamp-shape.ts";
import type { Entry, PendingInk, Point, SavedMark } from "./types.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

export class Stamps extends Part<Annotations> {
  /// The stamp's strokes in page-box points, upright on the page as shown.
  private stampStrokes(page: HTMLElement, from: Point, to: Point): number[][] {
    const at = placement(
      this.owner.tools.stamp!,
      from,
      to,
      [page.offsetWidth * 0.75, page.offsetHeight * 0.75],
      this.owner.tools.options.stampWidth,
    );
    return this.owner.tools.stamp!.strokes.map((s) => {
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

  startStamp(event: PointerEvent) {
    const scale = this.owner.pageBoxes.layoutScale(
      this.owner.pageBoxes.shownPage(),
    );
    const page = this.owner.pageBoxes.pageAt(
      event.clientX * scale,
      event.clientY * scale,
    );
    if (!page) {
      return;
    }
    event.preventDefault();
    if (this.owner.live.placing) {
      // its pointerup was lost
      this.owner.history.add(this.owner.live.placing.annotation);
    }
    const from = toShown(page, event.clientX * scale, event.clientY * scale);
    const annotation: PendingInk = {
      id: this.owner.history.newId(),
      page: +page.getAttribute("data-odr-page")!,
      type: "ink",
      stamp: true,
      strokes: this.stampStrokes(page, from, from),
      color: this.owner.tools.color.slice() as AnnotationColor,
      width: this.owner.tools.width,
    };
    this.owner.live.placing = {
      annotation,
      page,
      from,
      pointer: event.pointerId,
    };
    this.owner.live.node = this.owner.overlay.draw(annotation);
    page.setPointerCapture(event.pointerId);
  }

  moveStamp(event: PointerEvent) {
    const scale = this.owner.pageBoxes.layoutScale(
      this.owner.live.placing!.page,
    );
    const to = toShown(
      this.owner.live.placing!.page,
      event.clientX * scale,
      event.clientY * scale,
    );
    this.owner.live.placing!.annotation.strokes = this.stampStrokes(
      this.owner.live.placing!.page,
      this.owner.live.placing!.from,
      to,
    );
    this.owner.live.data = inkPath(this.owner.live.placing!.annotation.strokes);
    this.owner.live.scheduleFlush();
  }

  /// A cancelled gesture places nothing and keeps what redo would bring back;
  /// a placed stamp disarms the tool.
  endStamp(event: PointerEvent) {
    const annotation = this.owner.live.placing!.annotation;
    if (event.type === "pointerup") {
      this.moveStamp(event);
      this.owner.live.flushStroke();
    }
    this.owner.live.placing = null;
    this.owner.live.node = null;
    if (event.type !== "pointerup") {
      this.owner.redraw.redraw();
      return;
    }
    this.owner.history.add(annotation);
    // first, since a host may arm another tool as it hears of this one going
    this.owner.handles.select(annotation.id);
    this.owner.tools.arm(null);
    this.owner.events.changed();
  }

  /// Selects the topmost stamp a tap is on, or none.
  selectAt(event: PointerEvent) {
    const scale = this.owner.pageBoxes.layoutScale(
      this.owner.pageBoxes.shownPage(),
    );
    const page = this.owner.pageBoxes.pageAt(
      event.clientX * scale,
      event.clientY * scale,
    );
    const p = page && toBox(page, event.clientX * scale, event.clientY * scale);
    const marks: (SavedMark | Entry)[] = page
      ? [...this.owner.overlay.savedMarks(page), ...this.owner.history.pending]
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
    this.owner.handles.select(hit.length > 0 ? hit[hit.length - 1].id : null);
  }

  /// Takes hold of the selected stamp where @p event is on its grips.
  startAdjusting(event: PointerEvent): boolean {
    if (
      !this.owner.handles.grips ||
      !this.owner.handles.grips.contains(event.target as Node)
    ) {
      return false;
    }
    const mark = this.owner.handles.selectedMark()!;
    const page = this.owner.pageBoxes.pageOf(mark.page)!;
    const scale = this.owner.pageBoxes.layoutScale(page);
    event.preventDefault();
    this.owner.live.adjusting = {
      mark,
      strokes: null,
      page,
      pointer: event.pointerId,
      corner: (event.target as Element).getAttribute("data-odr-corner"),
      from: toBox(page, event.clientX * scale, event.clientY * scale),
    };
    this.owner.live.node = this.owner.overlay.nodeOf(mark);
    page.setPointerCapture(event.pointerId);
    return true;
  }

  /// Moves the stamp with the pointer, or sizes it from the corner opposite
  /// the one held.
  adjust(event: PointerEvent) {
    const scale = this.owner.pageBoxes.layoutScale(
      this.owner.live.adjusting!.page,
    );
    const p = toBox(
      this.owner.live.adjusting!.page,
      event.clientX * scale,
      event.clientY * scale,
    );
    const size = frameSize(this.owner.live.adjusting!.page).map(
      (length) => length * 0.75,
    );
    const box = extentOf(this.owner.live.adjusting!.mark.strokes);
    const by = [
      p[0] - this.owner.live.adjusting!.from[0],
      p[1] - this.owner.live.adjusting!.from[1],
    ];
    if (
      this.owner.live.adjusting!.strokes === null &&
      by[0] === 0 &&
      by[1] === 0
    ) {
      return;
    }
    const change = adjustment(box, size, by, this.owner.live.adjusting!.corner);
    if (change === null) {
      return;
    }
    if (
      this.owner.live.adjusting!.strokes === null &&
      this.owner.live.adjusting!.mark.saved
    ) {
      this.owner.live.node = this.owner.overlay.drawInPlace(
        this.owner.live.adjusting!.mark,
      );
    }
    this.owner.live.adjusting!.strokes = adjusted(
      this.owner.live.adjusting!.mark.strokes,
      change,
    );
    this.owner.live.data = inkPath(this.owner.live.adjusting!.strokes);
    this.owner.live.scheduleFlush();
    if (this.owner.handles.grips) {
      this.owner.handles.placeHandles(
        this.owner.live.adjusting!.page,
        this.owner.live.adjusting!.strokes,
      );
    }
  }

  /// One drag is one step of the history; a cancelled one is none.
  endAdjusting(event: PointerEvent) {
    if (event.type === "pointerup") {
      this.adjust(event);
    }
    const mark = this.owner.live.adjusting!.mark;
    const strokes = this.owner.live.adjusting!.strokes;
    this.owner.live.adjusting = null;
    this.owner.live.node = null;
    if (event.type === "pointerup" && strokes !== null) {
      const moved = Object.assign({}, mark, { strokes }) as PendingInk;
      if (mark.saved) {
        delete moved.saved;
        moved.id = this.owner.history.newId();
        this.owner.history.commit(
          this.owner.history.pending.concat([
            this.owner.history.erasure(mark),
            moved,
          ]),
        );
        this.owner.handles.keepSelected(moved.id);
      } else if (
        this.owner.history.pending.indexOf(mark as PendingInk) !== -1
      ) {
        this.owner.history.commit(
          this.owner.history.pending.map((a) => (a === mark ? moved : a)),
        );
      }
    }
    this.owner.redraw.redraw();
    this.owner.events.changed();
  }
}
