// The placed stamp that is selected, and its handles.

import { extentOf, turnTransform } from "./geometry.ts";
import { pending } from "./history.ts";
import { savedMarks } from "./overlay.ts";
import { frameOf, frameSize, pageOf, turnOf } from "./page-boxes.ts";
import type { Entry, PendingInk, SavedInk, SavedMark } from "./types.ts";

// the id of the placed stamp that shows its handles, null for none
let selected: number | string | null = null;

export let grips: HTMLElement | null = null;

/// Only a stamp is ever selected.
export function selectedMark(): PendingInk | SavedInk | null {
  let marks: (Entry | SavedMark)[] = pending;
  if (typeof selected === "string") {
    const page = pageOf(+selected.split(":")[0]);
    marks = page ? savedMarks(page) : [];
  }
  return (marks.filter((a) => a.id === selected)[0] || null) as
    PendingInk | SavedInk | null;
}

export function select(id: number | string | null) {
  selected = id;
  drawHandles();
}

/// Selects @p id, whose handles the next `redraw` draws.
export function keepSelected(id: number | string) {
  selected = id;
}

export function drawHandles() {
  if (grips) {
    grips.remove();
    grips = null;
  }
  const mark = selectedMark();
  const page = mark && pageOf(mark.page);
  if (!page) {
    return;
  }
  grips = document.createElement("div");
  grips.className = "an-handles";
  ["nw", "ne", "se", "sw"].forEach((corner) => {
    const handle = document.createElement("div");
    handle.setAttribute("data-odr-corner", corner);
    grips!.appendChild(handle);
  });
  placeHandles(page, mark!.strokes);
  frameOf(page).appendChild(grips);
}

export function placeHandles(page: HTMLElement, strokes: number[][]) {
  const box = extentOf(strokes);
  grips!.style.left = `${box[0]}pt`;
  grips!.style.top = `${box[1]}pt`;
  grips!.style.width = `${box[2] - box[0]}pt`;
  grips!.style.height = `${box[3] - box[1]}pt`;
  // as the overlay of a page that has not loaded
  if (frameOf(page) === page) {
    const size = frameSize(page);
    grips!.style.transformOrigin = `${-box[0]}pt ${-box[1]}pt`;
    grips!.style.transform = turnTransform(
      turnOf(page),
      `${size[0]}px`,
      `${size[1]}px`,
    );
  }
}
