// The overlay a cell is edited in: a textarea placed over the cell, what it
// holds, and how it is committed.

import type { CellPosition, EditRefusedReason } from "../../page-api";
import type { Stop } from "../lifecycle.ts";
import type { MadeCells, Op } from "../odr.ts";
import type { CellWriter, WrittenValue } from "./cell-writes.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import type { Formulas } from "./formulas.ts";
import { movedPosition } from "./ranges.ts";
import { WaitingField } from "./waiting-field.ts";

/// Resumes an editor past the ops that ran, null for ones not known.
export type Resume = (ops: Op[] | null) => void;

type Refuse = (reason: EditRefusedReason, column: number, row: number) => void;

export class CellOverlay {
  private readonly sheet: EditedSheet;
  private readonly formulas: Formulas;
  private readonly writer: CellWriter;
  private readonly waiting: WaitingField;
  private waits: Stop | null = null;
  private overlay: HTMLTextAreaElement | null = null;
  /// The rows and columns an edit past the content made for its cell, until
  /// a write takes them into its history or the edit ends without one.
  private created: MadeCells | null = null;
  private editingAt: CellPosition | null = null;
  /// What the editor opened with, null where that was typed.
  private opened: string | null = null;
  /// The value of the open editor as `pending` last gave it out, and its text.
  private given: { text: string; value: WrittenValue } | null = null;

  constructor(sheet: EditedSheet, formulas: Formulas, writer: CellWriter) {
    this.sheet = sheet;
    this.formulas = formulas;
    this.writer = writer;
    this.waiting = new WaitingField(sheet, writer, (field) => {
      this.compose(field);
    });
    const context = sheet.page.context;
    context.listen(sheet.element, "odr-sheet-select", this.waitSoon);
    context.listen(window, "focus", this.waitSoon);
    context.port.onResize(() => {
      if (this.overlay !== null) {
        this.place(
          sheet.api.cellAt(this.editingAt!.column, this.editingAt!.row)!,
        );
      }
    });
  }

  isOpen() {
    return this.overlay !== null;
  }

  /// Has a field wait on the selected cell for an input method, while no
  /// editor is open.
  readonly wait = () => {
    if (this.isOpen()) {
      this.waiting.leave();
    } else {
      this.waiting.follow();
    }
  };

  /// The same once the focus has settled: a blur tells before it has.
  private readonly waitSoon = () => {
    this.waits?.();
    this.waits = this.sheet.page.context.timeout(this.wait, 0);
  };

  /// Opens the editor in the @p field an input method types into.
  private compose(field: HTMLTextAreaElement) {
    const at = this.sheet.api.pinned()!;
    if (!this.edit(at.column!, at.row!, "", field)) {
      field.remove();
      return;
    }
    // A cancelled composition leaves the cell as it was. Later, as WebKit
    // tells of the end ahead of the text and the key.
    field.addEventListener(
      "compositionend",
      () => {
        this.sheet.page.context.timeout(() => {
          if (this.overlay === field && field.value === "") {
            this.close();
          }
        }, 0);
      },
      { once: true },
    );
  }

  // Offsets, not rects: blink scales a rect by the body zoom `viewport_js`
  // applies, and the overlay is laid out under that zoom.
  private place(cell: HTMLElement) {
    // a cell in a far chunk has no geometry until the chunk is laid out
    if (this.sheet.page.parts.chunks !== undefined) {
      this.sheet.page.parts.chunks.show(cell);
    }
    let left = 0;
    let top = 0;
    for (
      let node: HTMLElement | null = cell;
      node !== null;
      node = node.offsetParent as HTMLElement | null
    ) {
      left += node.offsetLeft;
      top += node.offsetTop;
    }
    const style = getComputedStyle(cell);
    const shown = this.overlay!.style;
    shown.left = `${left}px`;
    shown.top = `${top}px`;
    shown.width = `${cell.offsetWidth}px`;
    shown.height = `${cell.offsetHeight}px`;
    shown.textAlign = style.textAlign;
    shown.color = style.color;
    shown.fontFamily = style.fontFamily;
    shown.fontSize = style.fontSize;
    shown.fontStyle = style.fontStyle;
    shown.fontWeight = style.fontWeight;
    this.grow();
  }

  /// A line typed past the cell's height makes the overlay taller.
  private readonly grow = () => {
    const at = this.editingAt!;
    const overlay = this.overlay!;
    const least = this.sheet.api.cellAt(at.column, at.row)!.offsetHeight;
    overlay.style.height = `${least}px`;
    overlay.style.height = `${Math.max(least, overlay.scrollHeight)}px`;
  };

  /// Opens the editor over a cell, holding @p typed or the cell's own string,
  /// or in a @p field that has the focus and what is typed already.
  /// The raise is put back down: the overlay shows what it would have.
  edit(
    column: number,
    row: number,
    typed: string | null,
    field: HTMLTextAreaElement | null = null,
  ) {
    this.finish();
    if (!this.sheet.mode.isEnabled() || this.writer.refuseAt(column, row)) {
      return false;
    }
    let cell = this.sheet.api.cellAt(column, row);
    if (cell === null) {
      // an empty cell of the grid past the content gets its rows and columns
      // made first (`spreadsheet-editing.md` decision 14)
      if (!this.sheet.api.inGrid(column, row)) {
        return false;
      }
      const made = this.sheet.api.materialize(column, row);
      if (made === null) {
        this.sheet.refuse("unsupportedEdit", column, row);
        return false;
      }
      this.created = made;
      cell = this.sheet.api.cellAt(column, row)!;
    }
    this.sheet.api.pin({ column, row });
    this.sheet.api.lower();

    // typed input replaces the formula, so only an opened one needs the module
    const stated =
      typed === null ? cell.getAttribute("data-odr-formula") : null;
    const evaluator = this.formulas.ready();
    const input =
      stated !== null && evaluator !== null ? evaluator.toInput(stated) : null;
    if (stated !== null && input === null) {
      this.sheet.refuse("formulaInput", column, row);
      return false;
    }
    const value = this.sheet.api.valueAt(column, row);
    this.editingAt = { column, row };
    this.overlay = field ?? document.createElement("textarea");
    this.overlay.className = "odr-sheet-editor";
    this.overlay.removeAttribute("style");
    if (field === null) {
      this.overlay.value =
        typed ??
        (stated !== null
          ? `=${this.sheet.page.typedInput.localized(input!)}`
          : this.sheet.page.typedInput.spell(value!));
      // in the page first, so `place` can measure the lines it holds
      this.sheet.page.context.root.appendChild(this.overlay);
    }
    this.opened = typed === null ? this.overlay.value : null;
    this.place(cell);
    this.overlay.addEventListener("keydown", (event) => {
      this.key(event);
    });
    this.overlay.addEventListener("input", this.grow);
    this.overlay.addEventListener("blur", () => {
      this.finish();
    });
    this.overlay.focus();
    this.sheet.editing.selectionMoved();
    if (typed === null) {
      this.overlay.select();
    }
    return true;
  }

  close() {
    const input = this.overlay;
    this.given = null;
    this.overlay = null;
    this.editingAt = null;
    this.sheet.editing.selectionMoved();
    if (input !== null) {
      input.remove();
    }
    this.waitSoon();
    if (this.created !== null) {
      this.sheet.api.unmaterialize(this.created);
      this.created = null;
    }
  }

  private untouched() {
    return this.overlay!.value === this.opened;
  }

  /// Takes an open editor away while another participant's edit @p moves the
  /// cells, or while its own cell is made for it alone. The function it
  /// answers opens it again where the ops moved it to.
  suspend(moves: boolean): Resume {
    if (this.overlay === null || (!moves && this.created === null)) {
      return () => {};
    }
    const at = this.editingAt!;
    const cell =
      this.created === null ? this.sheet.api.cellAt(at.column, at.row) : null;
    const typed = this.untouched() ? null : this.overlay.value;
    const from = this.overlay.selectionStart;
    const end = this.overlay.selectionEnd;
    this.close();
    return (ops: Op[] | null) => {
      const to =
        cell !== null
          ? this.sheet.api.positionOf(cell)
          : ops === null
            ? null
            : movedPosition(ops, this.sheet.index, at);
      if (
        to !== null &&
        this.sheet.element.isConnected &&
        this.edit(to.column, to.row, typed) &&
        typed !== null
      ) {
        this.overlay!.setSelectionRange(from, end);
      }
    };
  }

  /// Ends an open edit: what it holds is committed, and a refused formula is
  /// dropped rather than left in an overlay nothing focuses again.
  finish() {
    if (!this.commit(0, 0)) {
      this.close();
    }
  }

  /// The value the editor holds. Null for a formula the page cannot take,
  /// which @p refused tells of: past the scope, without the evaluator, and
  /// where it does not parse.
  private typedValue(refused: Refuse): WrittenValue | null {
    const text = this.overlay!.value;
    const at = this.editingAt!;
    if (!text.startsWith("=")) {
      return this.sheet.page.typedInput.parse(text);
    }
    if (this.sheet.mode.scope() === "paragraph") {
      refused("outOfScope", at.column, at.row);
      return null;
    }
    const evaluator = this.formulas.ready();
    if (evaluator === null) {
      refused("formulaInput", at.column, at.row);
      return null;
    }
    const expression = evaluator.toFile(
      this.sheet.page.typedInput.delocalized(text.slice(1)),
    );
    if (expression === null) {
      refused("formulaInvalid", at.column, at.row);
      return null;
    }
    return { type: "formula", formula: expression };
  }

  /// The op that would commit the open editor, for a save that does not wait
  /// for it. The page stays as it is, so Escape still drops what is typed.
  pending(): Op[] {
    this.given = null;
    // a save tells of nothing, since the text may not be finished
    const value =
      this.overlay === null || this.untouched()
        ? null
        : this.typedValue(() => {});
    if (value === null) {
      return [];
    }
    const at = this.editingAt!;
    if (this.writer.holds(at.column, at.row, value)) {
      return [];
    }
    this.given = { text: this.overlay!.value, value };
    return [
      {
        op: "setCell",
        sheet: this.sheet.index,
        column: at.column,
        row: at.row,
        from: this.writer.valueBefore(at.column, at.row),
        value,
      },
    ];
  }

  /// Writes what a save took from the open editor, which stays open.
  takeGiven() {
    if (this.given === null) {
      return;
    }
    const taken = this.given;
    this.given = null;
    this.opened = taken.text;
    const at = this.editingAt!;
    if (this.writer.write(at.column, at.row, taken.value, this.created)) {
      this.created = null;
    }
  }

  /// Commits what is typed and moves the pin by (@p columns, @p rows). A
  /// refused formula leaves the editor open.
  private commit(columns: number, rows: number) {
    if (this.overlay === null) {
      return false;
    }
    const at = this.editingAt!;
    const typed = !this.untouched();
    const value = typed
      ? this.typedValue((reason, column, row) => {
          this.sheet.refuse(reason, column, row);
        })
      : null;
    if (typed && value === null) {
      return false;
    }
    const made = this.created;
    this.created = null;
    this.close();
    if (
      !(typed && this.writer.write(at.column, at.row, value!, made)) &&
      made !== null
    ) {
      this.sheet.api.unmaterialize(made);
    }
    this.sheet.api.pin(at);
    if (columns !== 0 || rows !== 0) {
      const next = {
        column: at.column + columns,
        row: rows === 0 ? at.row : this.sheet.api.rowBeside(at.row, rows),
      };
      if (!this.sheet.api.goToCell(next.column, next.row)) {
        this.sheet.refuseCut(next.column, next.row);
      }
    }
    return true;
  }

  /// The open editor's own keys, which no config takes away: they are the way
  /// out of the overlay.
  private key(event: KeyboardEvent) {
    // Typing is the overlay's, not the sheet's underneath it.
    event.stopPropagation();
    // the key is the input method's; WebKit tells by the code alone
    if (event.isComposing || event.keyCode === 229) {
      return;
    }
    if (event.key === "Escape") {
      this.close();
    } else if (
      event.key === "Enter" &&
      (event.altKey || event.ctrlKey || event.metaKey)
    ) {
      // a line break, as Alt+Enter in Excel and Ctrl+Enter in Calc
      const input = this.overlay!;
      input.setRangeText("\n", input.selectionStart, input.selectionEnd, "end");
      this.grow();
    } else if (event.key === "Enter") {
      this.commit(0, event.shiftKey ? -1 : 1);
    } else if (event.key === "Tab") {
      this.commit(event.shiftKey ? -1 : 1, 0);
    } else {
      return;
    }
    event.preventDefault();
    // ahead of a key that follows at once
    this.wait();
  }
}
