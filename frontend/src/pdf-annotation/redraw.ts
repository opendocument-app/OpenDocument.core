// Draws all there is anew.

import { drawHandles } from "./handles.ts";
import { isMark, pending } from "./history.ts";
import { live } from "./live.ts";
import { draw, drawInPlace, nodeOf, showSaved } from "./overlay.ts";
import { frameOf, pages } from "./page-boxes.ts";
import { layOut } from "./page-layout.ts";

export function redraw() {
  layOut();
  showSaved();
  pages().forEach((page) => {
    frameOf(page)
      .querySelectorAll(":scope > svg.an")
      .forEach((svg) => {
        svg.textContent = "";
      });
  });
  pending.filter(isMark).forEach(draw);
  if (live.placing) {
    draw(live.placing.annotation);
  }
  if (
    live.adjusting &&
    live.adjusting.strokes !== null &&
    live.adjusting.mark.saved
  ) {
    drawInPlace(live.adjusting.mark);
  }
  // a rebuild throws away the node a live stroke draws into
  const mark =
    live.stroke ||
    (live.placing && live.placing.annotation) ||
    (live.adjusting && live.adjusting.mark);
  live.node = mark ? nodeOf(mark) : null;
  drawHandles();
}
