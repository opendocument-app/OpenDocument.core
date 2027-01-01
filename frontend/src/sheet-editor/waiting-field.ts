// The unseen field on the selected cell. An input method composes only in a
// field that has the focus, so one waits there while no editor is open.

import { coarsePointer } from "../dom.ts";
import { columnName } from "../spreadsheet/notation.ts";
import type { PinnedCell } from "../../page-api";
import type { CellWriter } from "./cell-writes.ts";
import type { EditedSheet } from "./edited-sheet.ts";

export class WaitingField {
  private readonly sheet: EditedSheet;
  private readonly writer: CellWriter;
  private readonly open: (field: HTMLTextAreaElement) => void;
  private field: HTMLTextAreaElement | null = null;

  /// @p open makes the field the editor of the selected cell.
  constructor(
    sheet: EditedSheet,
    writer: CellWriter,
    open: (field: HTMLTextAreaElement) => void,
  ) {
    this.sheet = sheet;
    this.writer = writer;
    this.open = open;
    sheet.page.context.own(() => {
      this.leave();
    });
  }

  /// Goes onto the selected cell with the focus, or off the page where no
  /// cell takes what is typed.
  follow() {
    const at = this.sheet.api.pinned();
    const box =
      at !== null && this.takes(at)
        ? this.sheet.api.rectOf([at.column!, at.column!], [at.row!, at.row!])
        : null;
    if (box === null) {
      this.leave();
      return;
    }
    const field = (this.field ??= this.make());
    field.setAttribute("aria-label", columnName(at!.column!) + (at!.row! + 1));
    field.style.left = field.style.top = "0";
    // a zoom scales what is measured and not what is set
    const origin = field.getBoundingClientRect();
    const zoom = origin.width / field.offsetWidth || 1;
    field.style.left = `${(box.left - origin.left) / zoom}px`;
    field.style.top = `${(box.top - origin.top) / zoom}px`;
    field.style.height = `${box.height / zoom}px`;
    field.focus({ preventScroll: true });
  }

  private takes(at: PinnedCell) {
    const context = this.sheet.page.context;
    const active = document.activeElement;
    return (
      this.sheet.mode.isEnabled() &&
      context.takesKeys("navigation") &&
      at.column !== null &&
      at.row !== null &&
      this.writer.lockAt(at.column, at.row) === null &&
      // a tap opens the editor there, and a focus can raise the keyboard
      !coarsePointer() &&
      "inputMode" in context.root &&
      // the focus stays where the reader or the host put it
      document.hasFocus() &&
      (active === null ||
        active.contains(context.root) ||
        active.classList.contains("odr-sheet-waiting")) &&
      // text selected in a cell is the browser's to copy
      window.getSelection()?.isCollapsed !== false
    );
  }

  private make() {
    const field = document.createElement("textarea");
    field.className = "odr-sheet-waiting";
    field.inputMode = "none";
    field.style.cssText =
      "position:absolute;box-sizing:border-box;width:10px;margin:0;padding:0;" +
      "border:0;resize:none;overflow:hidden;opacity:0;pointer-events:none";
    const opens = (event: Event) => {
      // it is the editor already
      if (this.field !== field) {
        return;
      }
      // Option with Enter would replace the cell by an empty line
      if (field.value === "\n") {
        field.value = "";
      }
      if (event.type === "compositionstart" || field.value !== "") {
        this.field = null;
        this.open(field);
      }
    };
    field.addEventListener("compositionstart", opens);
    // dictation, an emoji panel and some input methods compose nothing
    field.addEventListener("input", opens);
    field.addEventListener("paste", (event) => {
      if (this.field === field) {
        event.preventDefault();
      }
    });
    this.sheet.page.context.root.appendChild(field);
    return field;
  }

  leave() {
    if (this.field !== null) {
      this.field.remove();
      this.field = null;
    }
  }
}
