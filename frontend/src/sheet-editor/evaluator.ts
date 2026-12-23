// The evaluator of `wasm/page` as one sheet uses it: formulas between the
// file's syntax and the typed one, moved with rows and columns, and values as
// it reads and answers them.

import { odr } from "../odr.ts";
import type {
  CellValue,
  FormulaName,
  FormulaResult,
  FormulaSettings,
  Op,
  PageModule,
} from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import { STRUCTURE_OPS } from "./ops.ts";

export class SheetEvaluator {
  readonly syntax: string;
  readonly settings: FormulaSettings;
  /// What a formula names the sheet, in lower case.
  readonly name: string;
  /// Null until it has loaded.
  module: PageModule | null = null;
  private readonly sheet: EditedSheet;
  /// the names of the whole document, and the ones local to this sheet
  private readonly names: FormulaName[];
  /// the row and column ops of the saves, which wait for the module
  private savedMoves: Op[] = [];
  private readonly locale: string;
  private booleanWords: [string, string] | null = null;
  private readonly movedFormulas = new Map<string, string | null>();

  constructor(
    sheet: EditedSheet,
    syntax: string,
    settings: FormulaSettings,
    names: FormulaName[],
  ) {
    this.sheet = sheet;
    this.syntax = syntax;
    this.settings = settings;
    this.names = names
      .filter((name) => name.sheet === null || name.sheet === sheet.id)
      .map((name) => ({
        name: name.name.toLowerCase(),
        sheet: name.sheet,
        expression: name.expression,
      }));
    this.locale = document.body.getAttribute("data-odr-locale") || "";
    this.name = sheet.name().toLowerCase();
  }

  /// Takes the @p module, with the boolean words the page shows.
  loaded(module: PageModule, shown: string[]) {
    this.module = module;
    this.booleanWords = module.booleanWords(this.locale, shown[0], shown[1]);
  }

  /// What the editor opens a formula on, null where that has no spelling.
  toInput(formula: string) {
    return this.module!.toInput(formula, this.syntax, this.locale);
  }

  /// What the file writes for a typed formula, null where it does not parse.
  toFile(input: string) {
    return this.module!.toFile(input, this.syntax, this.locale);
  }

  /// What @p formula reads, as `data-odr-reads` states it.
  reads(formula: string, names: FormulaName[]) {
    return this.module!.reads(
      formula,
      this.syntax,
      this.sheet.id,
      this.name,
      names,
    );
  }

  /// Keeps the row and column ops of a save for the names.
  saved(ops: Op[]) {
    this.savedMoves = this.savedMoves.concat(
      ops.filter((op) => STRUCTURE_OPS[op.op] !== undefined),
    );
  }

  /// @p formula after the row or column op @p op, null where the page cannot
  /// move it. A reference that names no sheet is on @p own, this sheet where
  /// it is left out, and on none where it is null.
  moved(formula: string | null, op: Op, own?: string | null): string | null {
    if (formula === null || this.module === null) {
      return null;
    }
    // spelled as `op.sheetName` is: the module folds the case of ASCII alone
    const on = own === undefined ? this.sheet.name() : own;
    const key = JSON.stringify([formula, on, op]);
    if (!this.movedFormulas.has(key)) {
      this.movedFormulas.set(
        key,
        this.module.move(formula, this.syntax, op.sheetName, op, on),
      );
    }
    return this.movedFormulas.get(key)!;
  }

  /// The names a formula here reads, as the row and column ops of the saves
  /// and of @p ops moved them.
  namesAfter(ops: Op[]): FormulaName[] {
    const all = this.savedMoves.concat(ops);
    return this.names.map((name) => {
      let expression = name.expression;
      all.forEach((op) => {
        if (STRUCTURE_OPS[op.op] !== undefined) {
          expression = this.moved(
            expression,
            op,
            name.sheet === null ? null : undefined,
          );
        }
      });
      return { name: name.name, sheet: name.sheet, expression };
    });
  }

  toFormula(value: CellValue): FormulaResult {
    switch (value.type) {
      case "number":
      case "time":
        return { type: "number", number: value.number };
      case "date":
        return {
          type: "number",
          number: this.module!.serial(value.number, this.settings),
        };
      case "boolean":
        return { type: "boolean", boolean: value.number !== 0 };
      case "error":
      case "string":
        return { type: value.type, text: value.text };
      default:
        return { type: "empty" };
    }
  }

  /// A result as `showValue` takes it, in the format the cell states.
  toShown(cell: Element, result: FormulaResult): CellValue | null {
    if (result.type === "number") {
      const code = cell.getAttribute("data-odr-format") || "";
      const category = this.module!.category(code);
      if (category === null) {
        return null;
      }
      const days = this.module!.days(result.number, this.settings);
      const text = this.module!.format(
        category === "date" ? this.module!.serial(days, {}) : result.number,
        code,
        this.locale,
        false,
      );
      if (text === null) {
        return null;
      }
      return {
        type: category,
        number: category === "date" ? days : result.number,
        text,
      };
    }
    if (result.type === "boolean") {
      return {
        type: "boolean",
        number: result.boolean ? 1 : 0,
        text: this.booleanWords![result.boolean ? 0 : 1],
      };
    }
    if (result.type === "empty") {
      return { type: "empty" };
    }
    return { type: result.type, text: result.text };
  }
}

/// The evaluator for @p sheet, null where the page carries none: `<body>`
/// states the syntax and the settings it computes with.
export function evaluatorOf(sheet: EditedSheet) {
  const syntax = document.body.getAttribute("data-odr-formula-syntax");
  if (syntax === null || !odr.editing.hasModule()) {
    return null;
  }
  let settings: FormulaSettings = {};
  let names: FormulaName[] = [];
  try {
    settings = JSON.parse(
      document.body.getAttribute("data-odr-formula-settings") || "{}",
    );
    names = JSON.parse(
      document.body.getAttribute("data-odr-formula-names") || "[]",
    );
  } catch (e) {
    return null;
  }
  return new SheetEvaluator(sheet, syntax, settings, names);
}
