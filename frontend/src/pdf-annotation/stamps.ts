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
  private get history() {
    return this.owner.history;
  }

  private get live() {
    return this.owner.live;
  }

  private get pageBoxes() {
    return this.owner.pageBoxes;
  }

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
    const scale = this.pageBoxes.layoutScale(this.pageBoxes.shownPage());
    const page = this.pageBoxes.pageAt(
      event.clientX * scale,
      event.clientY * scale,
    );
    if (!page) {
      return;
    }
    event.preventDefault();
    if (this.live.placing) {
      // its pointerup was lost
      this.history.add(this.live.placing.annotation);
    }
    const from = toShown(page, event.clientX * scale, event.clientY * scale);
    const annotation: PendingInk = {
      id: this.history.newId(),
      page: +page.getAttribute("data-odr-page")!,
      type: "ink",
      stamp: true,
      strokes: this.stampStrokes(page, from, from),
      color: this.owner.tools.color.slice() as AnnotationColor,
      width: this.owner.tools.width,
    };
    this.live.placing = {
      annotation,
      page,
      from,
      pointer: event.pointerId,
    };
    this.live.node = this.owner.overlay.draw(annotation);
    page.setPointerCapture(event.pointerId);
  }

  moveStamp(event: PointerEvent) {
    const placing = this.live.placing!;
    const scale = this.pageBoxes.layoutScale(placing.page);
    const to = toShown(
      placing.page,
      event.clientX * scale,
      event.clientY * scale,
    );
    placing.annotation.strokes = this.stampStrokes(
      placing.page,
      placing.from,
      to,
    );
    this.live.data = inkPath(placing.annotation.strokes);
    this.live.scheduleFlush();
  }

  /// A cancelled gesture places nothing and keeps what redo would bring back;
  /// a placed stamp disarms the tool.
  endStamp(event: PointerEvent) {
    const annotation = this.live.placing!.annotation;
    if (event.type === "pointerup") {
      this.moveStamp(event);
      this.live.flushStroke();
    }
    this.live.placing = null;
    this.live.node = null;
    if (event.type !== "pointerup") {
      this.owner.redraw.redraw();
      return;
    }
    this.history.add(annotation);
    // first, since a host may arm another tool as it hears of this one going
    this.owner.handles.select(annotation.id);
    this.owner.tools.arm(null);
    this.owner.events.changed();
  }

  /// Selects the topmost stamp a tap is on, or none.
  selectAt(event: PointerEvent) {
    const scale = this.pageBoxes.layoutScale(this.pageBoxes.shownPage());
    const page = this.pageBoxes.pageAt(
      event.clientX * scale,
      event.clientY * scale,
    );
    const p = page && toBox(page, event.clientX * scale, event.clientY * scale);
    const marks: (SavedMark | Entry)[] = page
      ? [...this.owner.overlay.savedMarks(page), ...this.history.pending]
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
    if (!this.owner.handles.grips?.contains(event.target as Node)) {
      return false;
    }
    const mark = this.owner.handles.selectedMark()!;
    const page = this.pageBoxes.pageOf(mark.page)!;
    const scale = this.pageBoxes.layoutScale(page);
    event.preventDefault();
    this.live.adjusting = {
      mark,
      strokes: null,
      page,
      pointer: event.pointerId,
      corner: (event.target as Element).getAttribute("data-odr-corner"),
      from: toBox(page, event.clientX * scale, event.clientY * scale),
    };
    this.live.node = this.owner.overlay.nodeOf(mark);
    page.setPointerCapture(event.pointerId);
    return true;
  }

  /// Moves the stamp with the pointer, or sizes it from the corner opposite
  /// the one held.
  adjust(event: PointerEvent) {
    const adjusting = this.live.adjusting!;
    const scale = this.pageBoxes.layoutScale(adjusting.page);
    const p = toBox(
      adjusting.page,
      event.clientX * scale,
      event.clientY * scale,
    );
    const size = frameSize(adjusting.page).map((length) => length * 0.75);
    const box = extentOf(adjusting.mark.strokes);
    const by = [p[0] - adjusting.from[0], p[1] - adjusting.from[1]];
    if (adjusting.strokes === null && by[0] === 0 && by[1] === 0) {
      return;
    }
    const change = adjustment(box, size, by, adjusting.corner);
    if (change === null) {
      return;
    }
    if (adjusting.strokes === null && adjusting.mark.saved) {
      this.live.node = this.owner.overlay.drawInPlace(adjusting.mark);
    }
    adjusting.strokes = adjusted(adjusting.mark.strokes, change);
    this.live.data = inkPath(adjusting.strokes);
    this.live.scheduleFlush();
    if (this.owner.handles.grips) {
      this.owner.handles.placeHandles(adjusting.page, adjusting.strokes);
    }
  }

  /// One drag is one step of the history; a cancelled one is none.
  endAdjusting(event: PointerEvent) {
    if (event.type === "pointerup") {
      this.adjust(event);
    }
    const adjusting = this.live.adjusting!;
    const mark = adjusting.mark;
    const strokes = adjusting.strokes;
    this.live.adjusting = null;
    this.live.node = null;
    if (event.type === "pointerup" && strokes !== null) {
      const moved = { ...mark, strokes } as PendingInk;
      if (mark.saved) {
        delete moved.saved;
        moved.id = this.history.newId();
        this.history.commit(
          this.history.pending.concat([this.history.erasure(mark), moved]),
        );
        this.owner.handles.keepSelected(moved.id);
      } else if (this.history.pending.includes(mark as PendingInk)) {
        this.history.commit(
          this.history.pending.map((a) => (a === mark ? moved : a)),
        );
      }
    }
    this.owner.redraw.redraw();
    this.owner.events.changed();
  }
}
