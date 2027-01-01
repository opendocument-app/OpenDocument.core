// Escape and Tab.

import { paragraphsAt } from "./caret.ts";
import { listOf } from "./lists.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

export class Keys extends Part<DocumentEditor> {
  // Escape in a text box on a slide selects the box, so Delete takes it
  readonly onEscape = (event: KeyboardEvent) => {
    if (
      event.key !== "Escape" ||
      !this.api.editing.isEnabled() ||
      !this.context.takesKeys("shortcuts")
    ) {
      return;
    }
    const frame = this.owner.caret.selectedIn(
      "[data-odr-page] .odr-text-frame[data-odr-id]",
    );
    if (frame !== null) {
      event.preventDefault();
      this.owner.caret.selectWhole(frame);
    }
  };

  // Tab and Shift+Tab move list items a level, and else from cell to cell;
  // outside both Tab types a tab, as it does in Word
  readonly onTab = (event: KeyboardEvent) => {
    if (
      event.key !== "Tab" ||
      event.ctrlKey ||
      event.metaKey ||
      event.altKey ||
      !this.api.editing.isEnabled() ||
      !this.context.takesKeys("shortcuts")
    ) {
      return;
    }
    const at = this.owner.caret.spanOf({});
    const paragraphs = at === null ? null : paragraphsAt(at);
    // a control the host put on the page keeps its Tab
    const target = event.target;
    if (
      paragraphs === null ||
      (target instanceof Element &&
        target !== this.context.root &&
        !(target as HTMLElement).isContentEditable)
    ) {
      return;
    }
    const list = listOf(paragraphs[0]);
    const cell = paragraphs[0].closest("td");
    event.preventDefault();
    if (list === null && cell !== null) {
      this.owner.tableGestures.moveToCell(cell, event.shiftKey);
      return;
    }
    // a selected object takes no text
    if (
      list === null &&
      (event.shiftKey || this.owner.caret.objectAt(at) !== null)
    ) {
      return;
    }
    if (this.owner.model.outOfScope(at!)) {
      this.owner.model.refuse(null, "outOfScope", at);
      return;
    }
    this.owner.composition.finishComposition();
    this.owner.model.withView(() => {
      this.owner.composition.recordWritten();
      if (list !== null) {
        this.owner.listGestures.shiftLevels(
          paragraphs,
          event.shiftKey ? -1 : 1,
          at!,
        );
        return;
      }
      this.owner.state.gesture += 1;
      const caret = this.owner.input.typeOver(at!, "\t", at!);
      if (caret === null) {
        this.owner.model.refuse(null, "range", at);
        return;
      }
      this.owner.edits.restore(caret);
    });
  };
}
