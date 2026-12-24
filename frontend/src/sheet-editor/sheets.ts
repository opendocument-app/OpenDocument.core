// The sheets of the page: inserting, removing and moving one, and the editor
// each gets.

import type { SheetOptions } from "../../page-api";
import type { Op } from "../odr.ts";
import { isIndex } from "./editors.ts";
import { SheetEditor } from "./sheet.ts";
import { Part } from "../lifecycle.ts";
import type { SheetEditing } from "./sheet-editing.ts";

/// What a host's sheet gesture asks for.
interface SheetRequest {
  sheet?: number;
  index?: number;
  name?: string;
}

export class Sheets extends Part<SheetEditing> {
  private readonly template = this.context.find<HTMLTemplateElement>(
    "template.odr-sheet-template",
  );

  /// What a host set on every sheet, for one that comes later.
  private readonly sheetOptions: Partial<SheetOptions> = {};

  /// The next `data-odr-sheet`, which a sheet keeps wherever it moves.
  private nextId = 0;

  /// Gives every one of @p tables its editor.
  bindSheets(tables: HTMLElement[]) {
    this.owner.editors.all = tables.map((table, index) => {
      const editor = new SheetEditor(this.owner, table);
      this.owner.editors.ofTable.set(table, editor);
      // a page of the whole workbook may have had its sheets moved
      if (this.template !== null) {
        editor.place(index);
      }
      this.nextId = Math.max(this.nextId, editor.id() + 1);
      return editor;
    });
  }

  /// Whether the workbook takes a sheet op.
  takesSheetOps() {
    return this.template !== null;
  }

  /// Merged into what is set, on every sheet; an unknown key throws.
  readonly setSheetOptions = (value: Partial<SheetOptions>) => {
    this.owner.editors.all.forEach((editor) => {
      editor.setOptions(value);
    });
    Object.assign(this.sheetOptions, value);
  };

  /// Takes the sheets as the page holds them now: an op names a sheet by its
  /// position at that time.
  private followSheets() {
    this.parts.sheets!.follow();
    this.owner.editors.all = this.parts.sheets!.all.map((api, index) => {
      let editor = this.owner.editors.ofTable.get(api.table);
      if (editor === undefined) {
        editor = new SheetEditor(this.owner, api.table);
        this.owner.editors.ofTable.set(api.table, editor);
        editor.setOptions(this.sheetOptions);
        if (this.api.editing.isEnabled()) {
          editor.enable();
        }
      }
      editor.place(index);
      return editor;
    });
  }

  private takeSheet(table: HTMLElement) {
    this.parts.sheets!.of(table)!.pin(null);
    table.remove();
    this.followSheets();
  }

  /// Puts @p table at @p index among the other sheets.
  private placeSheet(table: HTMLElement, index: number) {
    const others = this.owner.editors.all
      .map((editor) => editor.sheet.table)
      .filter((other) => other !== table);
    const last = others[others.length - 1];
    last.parentNode!.insertBefore(
      table,
      index < others.length ? others[index] : last.nextSibling,
    );
    this.followSheets();
  }

  /// Runs @p apply as the step that @p op is.
  private sheetStep(op: Op, apply: () => void, revert: () => void) {
    apply();
    this.owner.history.record({
      sheet: op.sheet === undefined ? op.index : op.sheet,
      table: null,
      replay: (move) => {
        this.owner.editors.all.forEach((editor) => {
          editor.close();
        });
        move();
        this.parts.editing.changed();
      },
      ops: [op],
      undo: revert,
      redo: apply,
    });
    this.parts.editing.changed();
  }

  /// @p name where a new sheet can take it, as `Spreadsheet::insert_sheet`
  /// decides it; a free one where it is empty, else null.
  private sheetName(name?: string) {
    const taken = this.api.editing
      .sheetNames()
      .map((other) => other.toLowerCase());
    if (name === undefined || name === "") {
      let number = taken.length + 1;
      while (taken.indexOf(`sheet${number}`) !== -1) {
        number += 1;
      }
      return `Sheet${number}`;
    }
    return typeof name === "string" &&
      !/[[\]*?:/\\]|^'|'$/.test(name) &&
      Array.from(name).length <= 31 &&
      taken.indexOf(name.toLowerCase()) === -1
      ? name
      : null;
  }

  /// Runs a sheet op; null where the page or the workbook cannot take it, else
  /// the sheet it was about.
  runSheetOp(op: Op) {
    if (this.template === null) {
      return null;
    }
    let table: HTMLElement;
    if (op.op === "insertSheet") {
      const name = this.sheetName(op.name);
      if (
        name === null ||
        !isIndex(op.index, this.owner.editors.all.length + 1)
      ) {
        return null;
      }
      table = document
        .importNode(this.template.content, true)
        .querySelector<HTMLElement>(".odr-sheet")!;
      table.setAttribute("data-odr-sheet", String(this.nextId++));
      table.setAttribute("data-odr-sheet-name", name);
      this.sheetStep(
        { op: "insertSheet", index: op.index, name },
        () => {
          this.placeSheet(table, op.index);
        },
        () => {
          this.takeSheet(table);
        },
      );
      const chunks = this.parts.chunks;
      if (chunks !== undefined) {
        table
          .querySelectorAll<HTMLElement>(".odr-chunk")
          .forEach(chunks.observe);
      }
      return table;
    }
    if (!isIndex(op.sheet, this.owner.editors.all.length)) {
      return null;
    }
    table = this.owner.editors.all[op.sheet].sheet.table;
    // a table that leaves its place blurs the cell editor, which would commit
    this.owner.editors.all[op.sheet].close();
    if (op.op === "removeSheet") {
      const kept = (this.template.getAttribute("data-odr-kept") || "").split(
        " ",
      );
      if (
        this.owner.editors.all.length === 1 ||
        kept.indexOf(table.getAttribute("data-odr-sheet")!) !== -1
      ) {
        return null;
      }
      this.sheetStep(
        { op: "removeSheet", sheet: op.sheet },
        () => {
          this.takeSheet(table);
        },
        () => {
          this.placeSheet(table, op.sheet);
        },
      );
      return table;
    }
    if (!isIndex(op.index, this.owner.editors.all.length)) {
      return null;
    }
    if (op.index !== op.sheet) {
      this.sheetStep(
        { op: "moveSheet", sheet: op.sheet, index: op.index },
        () => {
          this.placeSheet(table, op.index);
        },
        () => {
          this.placeSheet(table, op.sheet);
        },
      );
    }
    return table;
  }

  /// A host's sheet gesture. Without a `sheet` it is about the active one.
  sheetGesture(kind: "insertSheet" | "removeSheet" | "moveSheet") {
    return (request: SheetRequest) => {
      const current = this.owner.editors.active();
      current.finish();
      if (!this.api.editing.isEnabled()) {
        return false;
      }
      const op: Op = { op: kind };
      if (kind === "insertSheet") {
        op.index =
          request.index === undefined ? current.index() + 1 : request.index;
        op.name = request.name;
      } else {
        op.sheet =
          request.sheet === undefined ? current.index() : request.sheet;
        op.index = request.index;
      }
      const table = this.runSheetOp(op);
      if (table === null) {
        this.parts.editing.refuse("unsupportedEdit", {
          sheet: op.sheet === undefined ? null : op.sheet,
        });
        return false;
      }
      if (kind !== "removeSheet") {
        this.parts.sheets!.activate(table);
        // under a single-page layout, the sheet becomes the one shown
        if (this.parts.chunks !== undefined) {
          this.parts.chunks.show(table);
        }
        this.context.port.reveal(table, { block: "nearest" });
      }
      return true;
    };
  }
}
