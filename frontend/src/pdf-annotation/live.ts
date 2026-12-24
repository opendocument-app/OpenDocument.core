// The gesture under way and the mark it draws.

import type { Adjusting, Erasing, PendingInk, Placing } from "./types.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

export class Live extends Part<Annotations> {
  stroke: PendingInk | null = null;
  /// Of `stroke`; the other gestures have their own.
  pointer: number | null = null;
  // a stamp being placed, which is pending once the gesture ends
  placing: Placing | null = null;
  // the eraser going over a page, `saved` the file's marks it has not taken
  erasing: Erasing | null = null;
  // the selected stamp under a drag, `strokes` where the drag has them, null
  // before it moves
  adjusting: Adjusting | null = null;
  /// What draws the mark, and the path it gets with the next frame.
  node: SVGPathElement | null = null;
  data = "";

  private scheduled = false;

  livePointer(): number | null {
    const gesture = this.placing || this.erasing || this.adjusting;
    return this.stroke ? this.pointer : gesture ? gesture.pointer : null;
  }

  /// One dom write per frame; a pen reports faster than the page paints.
  readonly flushStroke = () => {
    this.scheduled = false;
    if (this.node) {
      this.node.setAttribute("d", this.data);
    }
  };

  /// Drops the gesture under way.
  drop() {
    this.stroke = this.placing = this.erasing = this.adjusting = null;
  }

  scheduleFlush() {
    if (!this.scheduled) {
      this.scheduled = true;
      this.context.frame(this.flushStroke);
    }
  }
}
