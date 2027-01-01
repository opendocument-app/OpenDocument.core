// The placed stamp that is selected, and its handles.

import { extentOf, turnTransform } from "../geometry.ts";
import { frameOf, frameSize, turnOf } from "../page-boxes.ts";
import type { Entry, PendingInk, SavedInk, SavedMark } from "../types.ts";
import { Part } from "../../lifecycle.ts";
import type { Annotations } from "../annotations.ts";

export class Handles extends Part<Annotations> {
  // the id of the placed stamp that shows its handles, null for none
  private selected: number | string | null = null;
  grips: HTMLElement | null = null;

  /// Only a stamp is ever selected.
  selectedMark(): PendingInk | SavedInk | null {
    let marks: (Entry | SavedMark)[] = this.owner.history.pending;
    if (typeof this.selected === "string") {
      const page = this.owner.pageBoxes.pageOf(+this.selected.split(":")[0]);
      marks = page ? this.owner.overlay.savedMarks(page) : [];
    }
    return (marks.find((a) => a.id === this.selected) ?? null) as
      PendingInk | SavedInk | null;
  }

  select(id: number | string | null) {
    this.selected = id;
    this.drawHandles();
  }

  /// Selects @p id, whose handles the next `redraw` draws.
  keepSelected(id: number | string) {
    this.selected = id;
  }

  drawHandles() {
    if (this.grips) {
      this.grips.remove();
      this.grips = null;
    }
    const mark = this.selectedMark();
    const page = mark && this.owner.pageBoxes.pageOf(mark.page);
    if (!page) {
      return;
    }
    this.grips = document.createElement("div");
    this.grips.className = "an-handles";
    ["nw", "ne", "se", "sw"].forEach((corner) => {
      const handle = document.createElement("div");
      handle.setAttribute("data-odr-corner", corner);
      this.grips!.appendChild(handle);
    });
    this.placeHandles(page, mark.strokes);
    frameOf(page).appendChild(this.grips);
  }

  placeHandles(page: HTMLElement, strokes: number[][]) {
    const box = extentOf(strokes);
    this.grips!.style.left = `${box[0]}pt`;
    this.grips!.style.top = `${box[1]}pt`;
    this.grips!.style.width = `${box[2] - box[0]}pt`;
    this.grips!.style.height = `${box[3] - box[1]}pt`;
    // as the overlay of a page that has not loaded
    if (frameOf(page) === page) {
      const size = frameSize(page);
      this.grips!.style.transformOrigin = `${-box[0]}pt ${-box[1]}pt`;
      this.grips!.style.transform = turnTransform(
        turnOf(page),
        `${size[0]}px`,
        `${size[1]}px`,
      );
    }
  }
}
