// Placing a stamp, selecting a placed one by a tap, and dragging it by its
// handles.

import type { AnnotationColor } from "../../../page-api";
import { extentOf } from "../geometry.ts";
import { frameSize, pointUnturned } from "../page-boxes.ts";
import { inkPath } from "./paths.ts";
import { adjusted, adjustment, placement } from "./stamp-shape.ts";
import type {
  Entry,
  PendingInk,
  Point,
  SavedInk,
  SavedMark,
} from "../types.ts";
import { Part } from "../../lifecycle.ts";
import type { Annotations } from "../annotations.ts";

interface Adjusting {
  mark: PendingInk | SavedInk;
  /// Where the drag has them, null before it moves.
  strokes: number[][] | null;
  page: HTMLElement;
  /// The one held, null for the stamp itself.
  corner: string | null;
  from: Point;
}

export class Stamps extends Part<Annotations> {
  private get history() {
    return this.owner.history;
  }

  private get gesture() {
    return this.owner.gesture;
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
        const p = pointUnturned(page, [
          at.x + s[i] * at.scale,
          at.y + s[i + 1] * at.scale,
        ]);
        out.push(p[0], p[1]);
      }
      return out;
    });
  }

  startStamp(page: HTMLElement, event: PointerEvent) {
    const from = this.pageBoxes.pointOn(page, event, true);
    const annotation: PendingInk = {
      id: this.history.newId(),
      page: +page.getAttribute("data-odr-page")!,
      type: "ink",
      stamp: true,
      strokes: this.stampStrokes(page, from, from),
      color: this.owner.tools.color.slice() as AnnotationColor,
      width: this.owner.tools.width,
    };
    this.gesture.start({
      page,
      pointer: event.pointerId,
      node: () => this.owner.overlay.draw(annotation),
      move: (move) => {
        const to = this.pageBoxes.pointOn(page, move, true);
        annotation.strokes = this.stampStrokes(page, from, to);
        this.gesture.data = inkPath(annotation.strokes);
        this.gesture.scheduleFlush();
      },
      end: (up) => this.endStamp(annotation, up),
      lost: () => this.history.add(annotation),
    });
  }

  /// A cancelled gesture places nothing and keeps what redo would bring back;
  /// a placed stamp disarms the tool.
  private endStamp(annotation: PendingInk, up: boolean) {
    if (!up) {
      this.owner.overlay.redraw();
      return;
    }
    this.gesture.flush();
    this.history.add(annotation);
    // first, since a host may arm another tool as it hears of this one going
    this.owner.handles.select(annotation.id);
    this.owner.tools.arm(null);
    this.owner.events.changed();
  }

  /// Selects the topmost stamp a tap is on, or none.
  selectAt(event: PointerEvent) {
    const page = this.pageBoxes.pageUnder(event);
    const p = page && this.pageBoxes.pointOn(page, event);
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
    event.preventDefault();
    const adjusting: Adjusting = {
      mark,
      strokes: null,
      page,
      corner: (event.target as Element).getAttribute("data-odr-corner"),
      from: this.pageBoxes.pointOn(page, event),
    };
    this.gesture.start({
      page,
      pointer: event.pointerId,
      node: () =>
        mark.saved && adjusting.strokes !== null
          ? this.owner.overlay.drawInPlace(page, mark)
          : this.owner.overlay.nodeOf(mark),
      move: (move) => this.adjust(adjusting, move),
      end: (up) => this.endAdjusting(adjusting, up),
    });
    return true;
  }

  /// Moves the stamp with the pointer, or sizes it from the corner opposite
  /// the one held.
  private adjust(adjusting: Adjusting, event: PointerEvent) {
    const mark = adjusting.mark;
    const p = this.pageBoxes.pointOn(adjusting.page, event);
    const size = frameSize(adjusting.page).map((length) => length * 0.75);
    const box = extentOf(mark.strokes);
    const by = [p[0] - adjusting.from[0], p[1] - adjusting.from[1]];
    const first = adjusting.strokes === null;
    if (first && by[0] === 0 && by[1] === 0) {
      return;
    }
    const change = adjustment(box, size, by, adjusting.corner);
    if (change === null) {
      return;
    }
    if (first && mark.saved) {
      this.gesture.node = this.owner.overlay.drawInPlace(adjusting.page, mark);
    }
    adjusting.strokes = adjusted(mark.strokes, change);
    this.gesture.data = inkPath(adjusting.strokes);
    this.gesture.scheduleFlush();
    if (this.owner.handles.grips) {
      this.owner.handles.placeHandles(adjusting.page, adjusting.strokes);
    }
  }

  /// One drag is one step of the history; a cancelled one is none.
  private endAdjusting(adjusting: Adjusting, up: boolean) {
    const mark = adjusting.mark;
    const strokes = adjusting.strokes;
    if (up && strokes !== null) {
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
    this.owner.refresh();
  }
}
