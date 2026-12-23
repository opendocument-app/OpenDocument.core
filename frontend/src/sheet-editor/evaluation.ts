// One recalculation of a sheet: what the module computes, and what its
// formulas read off the page.

import type {
  CellValue,
  FormulaMatrix,
  FormulaName,
  FormulaResult,
  FormulaSource,
  SheetExtent,
} from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import type { SheetEvaluator } from "./evaluator.ts";
import type { MovedReader } from "./readers.ts";

/// The expression @p name stands for on the sheet @p at: a name local to the
/// sheet before one of the whole document.
function expressionOf(names: FormulaName[], name: string, at: number) {
  const key = name.toLowerCase();
  let global: string | null = null;
  for (let i = 0; i < names.length; ++i) {
    if (names[i].name !== key) {
      continue;
    }
    if (names[i].sheet === at) {
      return names[i].expression;
    }
    if (names[i].sheet === null && global === null) {
      global = names[i].expression;
    }
  }
  return global;
}

/// Computes the marked formula cells of @p entries. Returns each marked
/// entry's result, null where the evaluator has none: also in a cycle.
/// @p computed is what the cells showed before a result went into them.
export function evaluate(
  sheet: EditedSheet,
  evaluator: SheetEvaluator,
  computed: Map<HTMLTableCellElement, CellValue>,
  entries: MovedReader[],
  names: FormulaName[],
) {
  // a formula without a result, which the file left to a reader, computes
  // where another reads it
  const stale = entries.filter(
    (entry) =>
      entry.marked ||
      sheet.shownValue(entry.cell, entry.at.column, entry.at.row).type ===
        "empty",
  );
  // `NOW` reads the moment of the edit, in days since 1899-12-30 local time
  const moment = new Date();
  const settings = Object.assign({}, evaluator.settings, {
    now:
      (moment.getTime() - moment.getTimezoneOffset() * 60000) / 86400000 +
      25569,
  });
  const answers = evaluator.module!.recalculate(
    stale.map((entry) => ({
      column: entry.at.column,
      row: entry.at.row,
      formula: entry.formula,
      array: entry.array,
      wanted: entry.marked,
    })),
    evaluator.syntax,
    sheet.id,
    settings,
    new PageCells(sheet, evaluator, computed, stale, names),
  );
  const results = new Map<MovedReader, FormulaResult | FormulaMatrix | null>();
  stale.forEach((entry, i) => {
    if (entry.marked) {
      results.set(entry, answers[i]);
    }
  });
  return results;
}

class PageCells implements FormulaSource {
  private readonly edited: EditedSheet;
  private readonly evaluator: SheetEvaluator;
  private readonly computed: Map<HTMLTableCellElement, CellValue>;
  private readonly names: FormulaName[];
  private readonly marked: Set<HTMLTableCellElement>;
  private whole: SheetExtent | null = null;

  constructor(
    edited: EditedSheet,
    evaluator: SheetEvaluator,
    computed: Map<HTMLTableCellElement, CellValue>,
    stale: MovedReader[],
    names: FormulaName[],
  ) {
    this.edited = edited;
    this.evaluator = evaluator;
    this.computed = computed;
    this.names = names;
    this.marked = new Set(
      stale.filter((entry) => entry.marked).map((entry) => entry.cell),
    );
  }

  name(name: string, sheet: number) {
    return expressionOf(this.names, name, sheet);
  }

  sheet(name: string) {
    return name.toLowerCase() === this.evaluator.name ? this.edited.id : null;
  }

  cell(sheet: number, column: number, row: number): FormulaResult | null {
    if (sheet !== this.edited.id) {
      return null;
    }
    const cell = this.edited.api.cellAt(column, row);
    if (cell === null) {
      // the page shows all of the sheet, or not what lies past the cut
      return this.edited.cut === null ? { type: "empty" } : null;
    }
    const position = this.edited.api.positionOf(cell)!;
    if (position.column !== column || position.row !== row) {
      return { type: "empty" };
    }
    if (this.marked.has(cell)) {
      // what a cycle starts from. An ods write drops the result of what an
      // edit reaches, so a save starts from 0
      return this.evaluator.syntax === "opendocument"
        ? { type: "empty" }
        : this.evaluator.toFormula(
            this.computed.get(cell) ??
              this.edited.shownValue(cell, column, row),
          );
    }
    return this.evaluator.toFormula(this.edited.shownValue(cell, column, row));
  }

  extent(): SheetExtent {
    const cut = this.edited.cut;
    if (cut !== null) {
      return { columns: cut.columns, rows: cut.rows };
    }
    if (this.whole === null) {
      const extent = { columns: 0, rows: 0 };
      this.edited.table.querySelectorAll("td").forEach((cell) => {
        const at = this.edited.api.positionOf(cell);
        if (at !== null) {
          extent.rows = Math.max(extent.rows, at.row + 1);
          extent.columns = Math.max(extent.columns, at.column + 1);
        }
      });
      this.whole = extent;
    }
    return this.whole;
  }
}
