// Draws all there is anew.

import { isMark } from "./history.ts";
import { frameOf } from "./page-boxes.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

export class Redraw extends Part<Annotations> {
  private get live() {
    return this.owner.live;
  }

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
    if (this.live.placing) {
      this.owner.overlay.draw(this.live.placing.annotation);
    }
    if (
      this.live.adjusting &&
      this.live.adjusting.strokes !== null &&
      this.live.adjusting.mark.saved
    ) {
      this.owner.overlay.drawInPlace(this.live.adjusting.mark);
    }
    // a rebuild throws away the node a live stroke draws into
    const mark =
      this.live.stroke ??
      this.live.placing?.annotation ??
      this.live.adjusting?.mark;
    this.live.node = mark ? this.owner.overlay.nodeOf(mark) : null;
    this.owner.addedPages.mirror();
    this.owner.handles.drawHandles();
  };
}
