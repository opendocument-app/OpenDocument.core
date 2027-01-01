// What the gestures that insert and remove share: whether one may go ahead,
// the page it takes, and where the caret goes.

import type { Refusal } from "../odr.ts";
import { besideRuns, endOfText } from "./caret.ts";
import { paragraphOf } from "./model.ts";
import type { Place } from "./model.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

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
  for (const paragraph of paragraphs) {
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
      return besideRuns(paragraph);
    }
    before = paragraph;
  }
  return before === null ? null : endOfText(before);
}

export class ObjectGestures extends Part<DocumentEditor> {
  /// Whether any of @p page is on screen.
  private inView(page: Element) {
    if (page.getClientRects().length === 0) {
      return false;
    }
    const box = this.api.getViewportRect
      ? this.api.getViewportRect(page)!
      : page.getBoundingClientRect();
    const shown = this.context.port.shown;
    return box.bottom > shown.top && box.top < shown.bottom;
  }

  /// The page a gesture without one takes: the selected one, else the current
  /// one. A selection can stay behind on a slide the reader scrolled away
  /// from, or that `single` no longer shows.
  gesturePage() {
    const selected = this.owner.model.selectedPage();
    if (selected !== null && this.inView(selected)) {
      return selected;
    }
    const index =
      typeof this.api.getPage === "function" ? this.api.getPage() : null;
    return (
      (index === null ? selected : this.owner.model.pages()[index]) ?? null
    );
  }

  /// Puts the caret into the first paragraph of @p element, if it holds one.
  caretInto(element: Element) {
    const paragraph = element.querySelector<HTMLElement>("x-p[data-odr-id]");
    if (paragraph !== null) {
      this.owner.edits.restore(besideRuns(paragraph));
    }
  }

  /// Whether a structural edit may go ahead; @p insert names what it puts
  /// in, which the file has to take.
  structureAllowed(detail: Refusal, insert?: string) {
    this.owner.composition.recordWritten();
    if (!this.api.editing.isEnabled()) {
      return false;
    }
    if (this.api.editing.scope() === "paragraph") {
      this.parts.editing.refuse("outOfScope", detail);
      return false;
    }
    if (
      insert !== undefined &&
      !this.owner.model.offers("data-odr-inserts", insert)
    ) {
      this.parts.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    return true;
  }

  /// Removes @p element, which the selection holds whole.
  removeWhole(element: HTMLElement) {
    this.owner.history.beginGesture();
    if (!this.api.editing.isEnabled()) {
      this.owner.model.refuse("readOnly", null);
      return false;
    }
    if (this.api.editing.scope() === "paragraph") {
      this.owner.model.refuse("outOfScope", null);
      return false;
    }
    const parent = element.parentNode!;
    const index = Array.from(parent.childNodes).indexOf(element);
    const beside = placeBeside(element);
    this.owner.history.perform(this.owner.removed.removeElement(element));
    if (beside !== null) {
      this.owner.edits.restore(beside);
    } else if (this.owner.model.viewAdapter() && paragraphOf(parent) === null) {
      // the pages show no place outside every paragraph
      window.getSelection()!.removeAllRanges();
    } else {
      const caret = document.createRange();
      caret.setStart(parent, index);
      caret.collapse(true);
      this.owner.model.selectSource(caret);
    }
    this.owner.format.reportSelection(true);
    return true;
  }
}
