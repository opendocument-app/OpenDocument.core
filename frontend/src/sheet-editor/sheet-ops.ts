// The sheets of the page: inserting, removing and moving one, and the editor
// each gets.

import type { SheetOptions } from "../../page-api";
import type { Op } from "../odr.ts";
import { isIndex } from "./editors.ts";
import { SheetEditor } from "./sheet.ts";
import { Part } from "../lifecycle.ts";
import type { WorkbookEditor } from "./workbook-editor.ts";

/// What a host's sheet gesture asks for.
interface SheetRequest {
  sheet?: number;
  index?: number;
  name?: string;
}

export class SheetOps extends Part<WorkbookEditor> {
  private get editors() {
    return this.owner.editors;
  }

  private readonly template = this.context.find<HTMLTemplateElement>(
    "template.odr-sheet-template",
  );

  /// What a host set on every sheet, for one that comes later.
  private readonly sheetOptions: Partial<SheetOptions> = {};

  /// The next `data-odr-sheet`, which a sheet keeps wherever it moves.
  private nextId = 0;

  /// Gives every one of @p elements its editor.
  bindSheets(elements: HTMLElement[]) {
    this.editors.all = elements.map((element, index) => {
      const editor = new SheetEditor(this.owner, element);
      this.editors.ofElement.set(element, editor);
      // a page of the whole workbook may have had its sheets moved
      if (this.template !== null) {
        editor.sheet.index = index;
      }
      this.nextId = Math.max(this.nextId, editor.sheet.id + 1);
      return editor;
    });
  }

  /// Whether the workbook takes a sheet op.
  takesSheetOps() {
    return this.template !== null;
  }

  /// Merged into what is set, on every sheet; an unknown key throws.
  readonly setSheetOptions = (value: Partial<SheetOptions>) => {
    this.editors.all.forEach((editor) => {
      editor.gestures.setOptions(value);
    });
    Object.assign(this.sheetOptions, value);
  };

  /// Takes the sheets as the page holds them now: an op names a sheet by its
  /// position at that time.
  private followSheets() {
    this.parts.sheets!.follow();
    this.editors.all = this.parts.sheets!.all.map((api, index) => {
      let editor = this.editors.ofElement.get(api.element);
      if (editor === undefined) {
        editor = new SheetEditor(this.owner, api.element);
        this.editors.ofElement.set(api.element, editor);
        editor.gestures.setOptions(this.sheetOptions);
        if (this.api.editing.isEnabled()) {
          editor.enable();
        }
      }
      editor.sheet.index = index;
      return editor;
    });
  }

  private takeSheet(element: HTMLElement) {
    this.parts.sheets!.of(element)!.pin(null);
    element.remove();
    this.followSheets();
  }

  /// Puts @p element at @p index among the other sheets.
  private placeSheet(element: HTMLElement, index: number) {
    const others = this.editors.all
      .map((editor) => editor.sheet.element)
      .filter((other) => other !== element);
    const last = others[others.length - 1];
    last.parentNode!.insertBefore(
      element,
      index < others.length ? others[index] : last.nextSibling,
    );
    this.followSheets();
  }

  /// Runs @p apply as the step that @p op is.
  private sheetStep(op: Op, apply: () => void, revert: () => void) {
    this.owner.history.run(
      { sheet: op.sheet ?? op.index, element: null, ops: [op] },
      apply,
      revert,
      this.editors.close,
    );
  }

  /// @p name where a new sheet can take it, as `Spreadsheet::insert_sheet`
  /// decides it; a free one where it is empty, else null.
  private sheetName(name?: string) {
    const taken = this.api.editing
      .sheetNames()
      .map((other) => other.toLowerCase());
    if (name === undefined || name === "") {
      let number = taken.length + 1;
      while (taken.includes(`sheet${number}`)) {
        number += 1;
      }
      return `Sheet${number}`;
    }
    return typeof name === "string" &&
      !/[[\]*?:/\\]|^'|'$/.test(name) &&
      Array.from(name).length <= 31 &&
      !taken.includes(name.toLowerCase())
      ? name
      : null;
  }

  /// Runs a sheet op; null where the page or the workbook cannot take it, else
  /// the sheet it was about.
  runSheetOp(op: Op) {
    if (this.template === null) {
      return null;
    }
    let element: HTMLElement;
    if (op.op === "insertSheet") {
      const name = this.sheetName(op.name);
      if (name === null || !isIndex(op.index, this.editors.all.length + 1)) {
        return null;
      }
      element = document
        .importNode(this.template.content, true)
        .querySelector<HTMLElement>(".odr-sheet")!;
      element.setAttribute("data-odr-sheet", String(this.nextId++));
      element.setAttribute("data-odr-sheet-name", name);
      this.sheetStep(
        { op: "insertSheet", index: op.index, name },
        () => {
          this.placeSheet(element, op.index);
        },
        () => {
          this.takeSheet(element);
        },
      );
      const chunks = this.parts.chunks;
      if (chunks !== undefined) {
        element
          .querySelectorAll<HTMLElement>(".odr-chunk")
          .forEach(chunks.observe);
      }
      return element;
    }
    if (!isIndex(op.sheet, this.editors.all.length)) {
      return null;
    }
    element = this.editors.all[op.sheet].sheet.element;
    // an element that leaves its place blurs the cell editor, which would commit
    this.editors.all[op.sheet].overlay.close();
    if (op.op === "removeSheet") {
      const kept = (this.template.getAttribute("data-odr-kept") || "").split(
        " ",
      );
      if (
        this.editors.all.length === 1 ||
        kept.includes(element.getAttribute("data-odr-sheet")!)
      ) {
        return null;
      }
      this.sheetStep(
        { op: "removeSheet", sheet: op.sheet },
        () => {
          this.takeSheet(element);
        },
        () => {
          this.placeSheet(element, op.sheet);
        },
      );
      return element;
    }
    if (!isIndex(op.index, this.editors.all.length)) {
      return null;
    }
    if (op.index !== op.sheet) {
      this.sheetStep(
        { op: "moveSheet", sheet: op.sheet, index: op.index },
        () => {
          this.placeSheet(element, op.index);
        },
        () => {
          this.placeSheet(element, op.sheet);
        },
      );
    }
    return element;
  }

  /// A host's sheet gesture. Without a `sheet` it is about the active one.
  sheetGesture(kind: "insertSheet" | "removeSheet" | "moveSheet") {
    return (request?: SheetRequest | null) => {
      request ??= {};
      const current = this.editors.active();
      current.overlay.finish();
      if (!this.api.editing.isEnabled()) {
        return false;
      }
      const op: Op = { op: kind };
      if (kind === "insertSheet") {
        op.index = request.index ?? current.sheet.index + 1;
        op.name = request.name ?? undefined;
      } else {
        op.sheet = request.sheet ?? current.sheet.index;
        op.index = request.index;
      }
      const element = this.runSheetOp(op);
      if (element === null) {
        this.parts.editing.refuse("unsupportedEdit", {
          sheet: op.sheet === undefined ? null : op.sheet,
        });
        return false;
      }
      if (kind !== "removeSheet") {
        this.parts.sheets!.activate(element);
        // under a single-page layout, the sheet becomes the one shown
        if (this.parts.chunks !== undefined) {
          this.parts.chunks.show(element);
        }
        this.context.port.reveal(element, { block: "nearest" });
      }
      return true;
    };
  }
}
