// What the gestures that insert and remove share: whether one may go ahead,
// the page it takes, and where the caret goes.

import { odr } from "../odr.ts";
import type { Refusal } from "../odr.ts";
import type { Place } from "./caret.ts";
import { recordWritten } from "./composition.ts";
import { restore } from "./edits.ts";
import { reportSelection } from "./format.ts";
import { perform } from "./history.ts";
import {
  offers,
  pages,
  paragraphOf,
  refuse,
  runsOf,
  selectedPage,
  selectSource,
  viewAdapter,
} from "./model.ts";
import { removeElement } from "./removed.ts";
import { state } from "./state.ts";

/// Whether any of @p page is in the viewport.
function inView(page: Element) {
  if (page.getClientRects().length === 0) {
    return false;
  }
  const box = odr.getViewportRect
    ? odr.getViewportRect(page)!
    : page.getBoundingClientRect();
  return box.bottom > 0 && box.top < window.innerHeight;
}

/// The page a gesture without one takes: the selected one, else the current
/// one. A selection can stay behind on a slide the reader scrolled away
/// from, or that `single` no longer shows.
export function gesturePage() {
  const selected = selectedPage();
  if (selected !== null && inView(selected)) {
    return selected;
  }
  const index = typeof odr.getPage === "function" ? odr.getPage() : null;
  return (index === null ? selected : pages()[index]) || null;
}

/// Puts the caret into the first paragraph of @p element, if it holds one.
export function caretInto(element: Element) {
  const paragraph = element.querySelector<HTMLElement>("x-p[data-odr-id]");
  if (paragraph !== null) {
    restore({ run: null, paragraph, offset: 0 });
  }
}

/// Whether a structural edit may go ahead; @p insert names what it puts
/// in, which the file has to take.
export function structureAllowed(detail: Refusal, insert?: string) {
  recordWritten();
  if (!odr.editing.isEnabled()) {
    return false;
  }
  if (odr.editing.scope() === "paragraph") {
    odr.editing.refuse("outOfScope", detail);
    return false;
  }
  if (insert !== undefined && !offers("data-odr-inserts", insert)) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  return true;
}

/// Removes @p element, which the selection holds whole.
export function removeWhole(element: HTMLElement) {
  state.gesture += 1;
  if (!odr.editing.isEnabled()) {
    refuse(null, "readOnly", null);
    return false;
  }
  if (odr.editing.scope() === "paragraph") {
    refuse(null, "outOfScope", null);
    return false;
  }
  const parent = element.parentNode!;
  const index = Array.from(parent.childNodes).indexOf(element);
  const beside = placeBeside(element);
  perform(removeElement(element));
  if (beside !== null) {
    restore(beside);
  } else if (viewAdapter() && paragraphOf(parent) === null) {
    // the pages show no place outside every paragraph
    window.getSelection()!.removeAllRanges();
  } else {
    const caret = document.createRange();
    caret.setStart(parent, index);
    caret.collapse(true);
    selectSource(caret);
  }
  reportSelection(true);
  return true;
}

/// Where the caret goes once @p element, a block of a text, is gone: the
/// start of the paragraph after it, else the end of the one before. Null
/// without either, and for an element in a paragraph or on a slide.
function placeBeside(element: Element): Place | null {
  const flow = element.closest(".odr-page-body, .odr-text-flow");
  if (flow === null || paragraphOf(element.parentNode) !== null) {
    return null;
  }
  let before: HTMLElement | null = null;
  const paragraphs = flow.querySelectorAll<HTMLElement>("x-p[data-odr-id]");
  for (let i = 0; i < paragraphs.length; ++i) {
    const paragraph = paragraphs[i];
    // one in a text box or a comment is not beside the element
    if (
      element.contains(paragraph) ||
      paragraphOf(paragraph.parentNode) !== null
    ) {
      continue;
    }
    if (
      element.compareDocumentPosition(paragraph) &
      Node.DOCUMENT_POSITION_FOLLOWING
    ) {
      return { run: null, offset: 0, paragraph };
    }
    before = paragraph;
  }
  if (before === null) {
    return null;
  }
  const last = runsOf(before).pop();
  return last === undefined
    ? { run: null, offset: 0, paragraph: before }
    : { run: last, offset: last.textContent.length, paragraph: before };
}
