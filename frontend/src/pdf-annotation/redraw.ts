// Draws all there is anew.

import { isMark } from "./history.ts";
import { frameOf } from "./page-boxes.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

export class Redraw extends Part<Annotations> {
  readonly redraw = () => {
    this.owner.pageLayout.layOut();
    this.owner.overlay.showSaved();
    this.owner.pageBoxes.pages().forEach((page) => {
      frameOf(page)
        .querySelectorAll(":scope > svg.an")
        .forEach((svg) => {
          svg.textContent = "";
        });
    });
    this.owner.history.pending.filter(isMark).forEach(this.owner.overlay.draw);
    if (this.owner.live.placing) {
      this.owner.overlay.draw(this.owner.live.placing.annotation);
    }
    if (
      this.owner.live.adjusting &&
      this.owner.live.adjusting.strokes !== null &&
      this.owner.live.adjusting.mark.saved
    ) {
      this.owner.overlay.drawInPlace(this.owner.live.adjusting.mark);
    }
    // a rebuild throws away the node a live stroke draws into
    const mark =
      this.owner.live.stroke ||
      (this.owner.live.placing && this.owner.live.placing.annotation) ||
      (this.owner.live.adjusting && this.owner.live.adjusting.mark);
    this.owner.live.node = mark ? this.owner.overlay.nodeOf(mark) : null;
    this.owner.handles.drawHandles();
  };
}
