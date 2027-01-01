// The marks of the empty frames on a slide or a drawing page, for
// `document.css`.

import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

export class EmptyFrames extends Part<DocumentEditor> {
  // a lazy slide fills after the mode was turned on
  readonly onChunkFilled = (event: Event) => {
    if (this.api.editing.isEnabled()) {
      this.mark(event.target as HTMLElement);
    }
  };

  unmark() {
    this.context
      .findAll(".odr-text-frame-empty")
      .forEach((frame) => frame.classList.remove("odr-text-frame-empty"));
  }

  /// Marks the empty frames of @p page, or of every page where it is
  /// undefined; a null page is none.
  mark(page?: HTMLElement | null) {
    const scopes =
      page === undefined
        ? this.owner.model.pages()
        : page === null
          ? []
          : [page];
    scopes.forEach((scope) => {
      scope.querySelectorAll(".odr-text-frame").forEach((frame) => {
        const empty = Array.from(frame.querySelectorAll("x-p")).every(
          (paragraph) => paragraph.textContent === "",
        );
        frame.classList.toggle("odr-text-frame-empty", empty);
      });
    });
  }
}
