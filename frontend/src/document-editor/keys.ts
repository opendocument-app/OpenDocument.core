// Escape and Tab.

import { odr } from "../odr.ts";
import { paragraphsAt, rangeOf, selectedIn, selectWhole } from "./caret.ts";
import { finishComposition, recordWritten } from "./composition.ts";
import { restore } from "./edits.ts";
import { typeOver } from "./input.ts";
import { shiftLevels } from "./list-gestures.ts";
import { listOf } from "./lists.ts";
import { outOfScope, refuse, withView } from "./model.ts";
import { state } from "./state.ts";
import { moveToCell } from "./table-gestures.ts";

// Escape in a text box on a slide selects the box, so Delete takes it
export function onEscape(event: KeyboardEvent) {
  if (
    event.key !== "Escape" ||
    !odr.editing.isEnabled() ||
    !odr.takesKeys("shortcuts")
  ) {
    return;
  }
  const frame = selectedIn("[data-odr-page] .odr-text-frame[data-odr-id]");
  if (frame !== null) {
    event.preventDefault();
    selectWhole(frame);
  }
}

// Tab and Shift+Tab move list items a level, and else from cell to cell;
// outside both Tab types a tab, as it does in Word
export function onTab(event: KeyboardEvent) {
  if (
    event.key !== "Tab" ||
    event.ctrlKey ||
    event.metaKey ||
    event.altKey ||
    !odr.editing.isEnabled() ||
    !odr.takesKeys("shortcuts")
  ) {
    return;
  }
  const at = rangeOf({});
  const paragraphs = at === null ? null : paragraphsAt(at);
  // a control the host put on the page keeps its Tab
  const target = event.target;
  if (
    paragraphs === null ||
    (target instanceof Element &&
      target !== document.body &&
      !(target as HTMLElement).isContentEditable)
  ) {
    return;
  }
  const list = listOf(paragraphs[0]);
  const cell = paragraphs[0].closest("td");
  event.preventDefault();
  if (list === null && cell !== null) {
    moveToCell(cell, event.shiftKey);
    return;
  }
  if (list === null && event.shiftKey) {
    return;
  }
  if (outOfScope(at!)) {
    refuse(null, "outOfScope", at);
    return;
  }
  finishComposition();
  withView(() => {
    recordWritten();
    if (list !== null) {
      return shiftLevels(paragraphs, event.shiftKey ? -1 : 1, at!);
    }
    state.gesture += 1;
    const caret = typeOver(at!, "\t", at!);
    if (caret === null) {
      refuse(null, "range", at);
      return;
    }
    restore(caret);
  });
}
