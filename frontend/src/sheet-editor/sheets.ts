// The sheets of the page: inserting, removing and moving one, and the editor
// each gets.

import type { SheetOptions } from "../../page-api";
import { odr } from "../odr.ts";
import type { Op } from "../odr.ts";
import {
  active,
  editorOfTable,
  editors,
  isIndex,
  setEditors,
} from "./editors.ts";
import { record } from "./shared.ts";
import { SheetEditor } from "./sheet.ts";

/// What a host's sheet gesture asks for.
interface SheetRequest {
  sheet?: number;
  index?: number;
  name?: string;
}

let template: HTMLTemplateElement | null;
/// What a host set on every sheet, for one that comes later.
const sheetOptions: Partial<SheetOptions> = {};
/// The next `data-odr-sheet`, which a sheet keeps wherever it moves.
let nextId: number;

/// Gives every one of @p tables its editor.
export function bindSheets(tables: NodeListOf<HTMLElement>) {
  setEditors(Array.from(tables, (table) => new SheetEditor(table)));
  editors.forEach((editor) => {
    editorOfTable.set(editor.sheet.table, editor);
  });
  template = document.querySelector<HTMLTemplateElement>(
    "template.odr-sheet-template",
  );
  nextId = tables.length;
}

/// Whether the workbook takes a sheet op.
export function takesSheetOps() {
  return template !== null;
}

/// Merged into what is set, on every sheet; an unknown key throws.
export function setSheetOptions(value: Partial<SheetOptions>) {
  editors.forEach((editor) => {
    editor.setOptions(value);
  });
  Object.assign(sheetOptions, value);
}

/// Takes the sheets as the page holds them now: an op names a sheet by its
/// position at that time.
function followSheets() {
  odr.followSheets();
  setEditors(
    odr.sheets!.map((api, index) => {
      let editor = editorOfTable.get(api.table);
      if (editor === undefined) {
        editor = new SheetEditor(api.table);
        editorOfTable.set(api.table, editor);
        editor.setOptions(sheetOptions);
        if (odr.editing.isEnabled()) {
          editor.enable();
        }
      }
      editor.place(index);
      return editor;
    }),
  );
}

function takeSheet(table: HTMLElement) {
  odr.sheetFor(table)!.pin(null);
  table.remove();
  followSheets();
}

/// Puts @p table at @p index among the other sheets.
function placeSheet(table: HTMLElement, index: number) {
  const others = editors
    .map((editor) => editor.sheet.table)
    .filter((other) => other !== table);
  const last = others[others.length - 1];
  last.parentNode!.insertBefore(
    table,
    index < others.length ? others[index] : last.nextSibling,
  );
  followSheets();
}

/// Runs @p apply as the step that @p op is.
function sheetStep(op: Op, apply: () => void, revert: () => void) {
  apply();
  record({
    sheet: op.sheet === undefined ? op.index : op.sheet,
    table: null,
    replay(move) {
      editors.forEach((editor) => {
        editor.close();
      });
      move();
      odr.editing.changed();
    },
    ops: [op],
    undo: revert,
    redo: apply,
  });
  odr.editing.changed();
}

/// @p name where a new sheet can take it, as `Spreadsheet::insert_sheet`
/// decides it; a free one where it is empty, else null.
function sheetName(name?: string) {
  const taken = odr.editing.sheetNames().map((other) => other.toLowerCase());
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
export function runSheetOp(op: Op) {
  if (template === null) {
    return null;
  }
  let table: HTMLElement;
  if (op.op === "insertSheet") {
    const name = sheetName(op.name);
    if (name === null || !isIndex(op.index, editors.length + 1)) {
      return null;
    }
    table = document
      .importNode(template.content, true)
      .querySelector<HTMLElement>(".odr-sheet")!;
    table.setAttribute("data-odr-sheet", String(nextId++));
    table.setAttribute("data-odr-sheet-name", name);
    sheetStep(
      { op: "insertSheet", index: op.index, name },
      () => {
        placeSheet(table, op.index);
      },
      () => {
        takeSheet(table);
      },
    );
    if (odr.chunks !== undefined) {
      table.querySelectorAll<HTMLElement>(".odr-chunk").forEach((chunk) => {
        odr.chunks.observe(chunk);
      });
    }
    return table;
  }
  if (!isIndex(op.sheet, editors.length)) {
    return null;
  }
  table = editors[op.sheet].sheet.table;
  // a table that leaves its place blurs the cell editor, which would commit
  editors[op.sheet].close();
  if (op.op === "removeSheet") {
    const kept = (template.getAttribute("data-odr-kept") || "").split(" ");
    if (
      editors.length === 1 ||
      kept.indexOf(table.getAttribute("data-odr-sheet")!) !== -1
    ) {
      return null;
    }
    sheetStep(
      { op: "removeSheet", sheet: op.sheet },
      () => {
        takeSheet(table);
      },
      () => {
        placeSheet(table, op.sheet);
      },
    );
    return table;
  }
  if (!isIndex(op.index, editors.length)) {
    return null;
  }
  if (op.index !== op.sheet) {
    sheetStep(
      { op: "moveSheet", sheet: op.sheet, index: op.index },
      () => {
        placeSheet(table, op.index);
      },
      () => {
        placeSheet(table, op.sheet);
      },
    );
  }
  return table;
}

/// A host's sheet gesture. Without a `sheet` it is about the active one.
export function sheetGesture(
  kind: "insertSheet" | "removeSheet" | "moveSheet",
) {
  return function (request: SheetRequest) {
    const current = active();
    current.finish();
    if (!odr.editing.isEnabled()) {
      return false;
    }
    const op: Op = { op: kind };
    if (kind === "insertSheet") {
      op.index =
        request.index === undefined ? current.index() + 1 : request.index;
      op.name = request.name;
    } else {
      op.sheet = request.sheet === undefined ? current.index() : request.sheet;
      op.index = request.index;
    }
    const table = runSheetOp(op);
    if (table === null) {
      odr.editing.refuse("unsupportedEdit", {
        sheet: op.sheet === undefined ? null : op.sheet,
      });
      return false;
    }
    if (kind !== "removeSheet") {
      odr.activateSheet(table);
      // under a single-page layout, the sheet becomes the one shown
      if (odr.chunks !== undefined) {
        odr.chunks.show(table);
      }
      table.scrollIntoView({ block: "nearest" });
    }
    return true;
  };
}
