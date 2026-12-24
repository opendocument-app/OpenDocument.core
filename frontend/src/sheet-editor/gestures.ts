// The keys and clicks of a sheet, and the policy a host sets for them.

import type { CellPosition, SheetOptions } from "../../page-api";
import type { Cells } from "./cells.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import type { Formatting } from "./formatting.ts";
import type { CellOverlay } from "./overlay.ts";
import type { Structure } from "./structure.ts";
import type { SheetToggle } from "./styles.ts";

const CHORDS: Record<string, SheetToggle | undefined> = {
  b: "bold",
  i: "italic",
  u: "underline",
};

/// Whether a key at @p target types into a field the page or the host owns.
function typingIn(target: EventTarget | null) {
  return (
    target !== null &&
    ((target as HTMLElement).isContentEditable ||
      /^(INPUT|TEXTAREA|SELECT)$/.test((target as HTMLElement).tagName))
  );
}

export class Gestures {
  private readonly sheet: EditedSheet;
  private readonly cells: Cells;
  private readonly overlay: CellOverlay;
  private readonly formatting: Formatting;
  private readonly structure: Structure;
  /// Gesture policy, the viewer's to set. `editOnClick` unstated asks the
  /// pointer. `HtmlConfig::sheet_edit_on_click` states the start value.
  private readonly options: SheetOptions;

  constructor(
    sheet: EditedSheet,
    cells: Cells,
    overlay: CellOverlay,
    formatting: Formatting,
    structure: Structure,
  ) {
    this.sheet = sheet;
    this.cells = cells;
    this.overlay = overlay;
    this.formatting = formatting;
    this.structure = structure;
    const context = sheet.page.context;
    const onClick = context.root.getAttribute("data-odr-sheet-edit-on-click");
    this.options = {
      editOnClick: onClick === null ? null : onClick === "true",
      // the empty grid past the content, which `spreadsheet` draws
      grid: sheet.api.hasGrid(),
    };

    if (context.takesKeys("navigation")) {
      context.listen(
        document,
        "keydown",
        (event) => {
          this.pinnedKey(event);
        },
        true,
      );
    }
    // `spreadsheet` moves the pin; a move past the cut is refused here
    context.listen(sheet.table, "odr-sheet-move-refused", (event) => {
      if (this.sheet.editing.isEnabled()) {
        const at = event.detail;
        sheet.refuseCut(at.column, at.row);
      }
    });
    context.listen(sheet.table, "dblclick", (event) => {
      const at = this.sheet.editing.isEnabled()
        ? this.targetPosition(event)
        : null;
      if (at !== null) {
        overlay.edit(at.column, at.row, null);
      }
    });
    context.listen(sheet.table, "click", (event) => {
      this.click(event);
    });
    if (context.takesKeys("shortcuts")) {
      context.listen(
        document,
        "keydown",
        (event) => {
          this.chordKey(event);
        },
        true,
      );
    }
  }

  /// Merged into what is set; an unknown key throws.
  setOptions(value: Partial<SheetOptions> | null) {
    (Object.keys(value || {}) as (keyof SheetOptions)[]).forEach(
      <K extends keyof SheetOptions>(key: K) => {
        if (!Object.prototype.hasOwnProperty.call(this.options, key)) {
          throw new Error(`odr.editing: unknown sheet option ${key}`);
        }
        this.options[key] = value![key]!;
      },
    );
    this.options.grid = this.sheet.api.setGrid(this.options.grid);
  }

  getOptions() {
    const copy = {} as SheetOptions;
    (Object.keys(this.options) as (keyof SheetOptions)[]).forEach(
      <K extends keyof SheetOptions>(key: K) => {
        copy[key] = this.options[key];
      },
    );
    // `odr.sheet.setGrid` turns it too
    copy.grid = this.sheet.api.hasGrid();
    return copy;
  }

  /// What a pinned cell does with a key when no editor is open. Captured, so
  /// these never reach the pin and the sort beneath. The chord is `odr.editing`'s.
  private pinnedKey(event: KeyboardEvent) {
    if (
      !this.sheet.editing.isEnabled() ||
      this.overlay.isOpen() ||
      event.ctrlKey ||
      event.metaKey ||
      event.altKey ||
      typingIn(event.target)
    ) {
      return;
    }

    const at = this.sheet.api.pinned();
    const clears = event.key === "Delete" || event.key === "Backspace";
    if (at === null) {
      return;
    }
    // a pinned header names no one cell
    if (
      (at.column === null || at.row === null) &&
      (!clears || this.sheet.editing.scope() === "paragraph")
    ) {
      return;
    }

    if (event.key === "Enter" || event.key === "F2") {
      this.overlay.edit(at.column!, at.row!, null);
    } else if (clears) {
      if (this.sheet.editing.scope() === "paragraph") {
        if (!this.cells.refuseAt(at.column!, at.row!)) {
          this.cells.write(at.column!, at.row!, { type: "empty" });
        }
      } else {
        this.cells.clear(this.sheet.api.selectedCells());
      }
    } else if (event.key.length === 1) {
      this.overlay.edit(at.column!, at.row!, event.key);
    } else {
      return;
    }
    event.stopPropagation();
    event.preventDefault();
  }

  /// The formatting chords, where the config gives the scripts the shortcuts.
  private chordKey(event: KeyboardEvent) {
    if (
      !this.sheet.editing.isEnabled() ||
      this.overlay.isOpen() ||
      event.altKey ||
      !(event.ctrlKey || event.metaKey) ||
      typingIn(event.target)
    ) {
      return;
    }
    // a header selected: Shift with `+` inserts before it, `-` deletes, as in
    // Excel
    const pin = this.sheet.api.pinned();
    const axis =
      pin === null || (pin.column === null) === (pin.row === null)
        ? null
        : pin.column === null
          ? "row"
          : "column";
    if (
      axis !== null &&
      (event.key === "+" || (event.shiftKey && event.key === "="))
    ) {
      this.structure.edit(axis, true, false);
    } else if (axis !== null && event.key === "-" && !event.shiftKey) {
      this.structure.edit(axis, false, false);
    } else {
      const property = CHORDS[event.key.toLowerCase()];
      // an empty cell of the grid has no `td` yet, and `format` makes one
      const empty = pin !== null && pin.cell === null && pin.row !== null;
      if (
        property === undefined ||
        (this.sheet.api.selectedCells().length === 0 && !empty)
      ) {
        return;
      }
      this.formatting.toggle(property);
    }
    event.stopPropagation();
    event.preventDefault();
  }

  /// The cell under a click: a `td`, or in the grid past the content the
  /// empty cell the grid pinned for that click.
  private targetPosition(event: MouseEvent) {
    let at = this.sheet.api.positionOf((event.target as Element).closest("td"));
    if (
      at === null &&
      (event.target as Element).closest(
        ".odr-sheet-grid-below,.odr-sheet-grid-right",
      ) !== null
    ) {
      const pin = this.sheet.api.pinned();
      if (pin !== null && pin.cell === null) {
        at = { column: pin.column!, row: pin.row! };
      }
    }
    return at;
  }

  // A locked cell says so on the click, not on the double click. A shift
  // click spans a selection and opens nothing.
  private click(event: MouseEvent) {
    const at =
      this.sheet.editing.isEnabled() &&
      !this.overlay.isOpen() &&
      !event.shiftKey
        ? this.targetPosition(event)
        : null;
    if (at === null) {
      return;
    }
    if (this.cells.lockAt(at.column, at.row) !== null) {
      this.cells.refuseAt(at.column, at.row);
      return;
    }
    if (this.tapEdits()) {
      this.overlay.edit(at.column, at.row, null);
    }
  }

  /// Whether a click opens the editor, where a double click always does. The
  /// pointer answers only while `editOnClick` is unstated, because it is a
  /// guess: an android WebView reports a fine one on a touch screen.
  private tapEdits() {
    // `!= null` so an unset key a host passes reads as unstated, not as off
    if (this.options.editOnClick != null) {
      return !!this.options.editOnClick;
    }
    return (
      typeof window.matchMedia === "function" &&
      window.matchMedia("(pointer: coarse)").matches
    );
  }
}
