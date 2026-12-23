// One recalculation of a sheet: what its formulas read off the page, and the
// evaluator run on them.

import type {
  CellValue,
  FormulaMatrix,
  FormulaName,
  FormulaResult,
  FormulaSettings,
  FormulaSource,
  SheetExtent,
} from "../odr.ts";
import { Computation } from "./compute.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import type { SheetEvaluator } from "./evaluator.ts";
import { positionsOf, spread } from "./ranges.ts";
import type { MovedReader } from "./readers.ts";

/// A cell of an array formula's range, with its place in it.
interface ArrayCell {
  entry: MovedReader;
  column: number;
  row: number;
}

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
  const evaluation = new Evaluation(sheet, evaluator, computed, entries, names);
  evaluation.computation.run();
  return evaluation.computation.results;
}

class Evaluation {
  readonly computation: Computation<MovedReader>;
  private readonly sheet: EditedSheet;
  private readonly evaluator: SheetEvaluator;
  private readonly settings: FormulaSettings;
  private readonly source: FormulaSource;
  private readonly byCell = new Map<HTMLTableCellElement, MovedReader>();
  /// each other cell of an array formula's range
  private readonly owners = new Map<HTMLTableCellElement, ArrayCell>();
  private extent: SheetExtent | null = null;

  constructor(
    sheet: EditedSheet,
    evaluator: SheetEvaluator,
    computed: Map<HTMLTableCellElement, CellValue>,
    entries: MovedReader[],
    names: FormulaName[],
  ) {
    this.sheet = sheet;
    this.evaluator = evaluator;
    entries.forEach((entry) => {
      this.byCell.set(entry.cell, entry);
      positionsOf(entry)
        .slice(1)
        .forEach((at) => {
          const cell = this.sheet.api.cellAt(at.column, at.row);
          if (cell !== null) {
            this.owners.set(cell, {
              entry,
              column: at.column - entry.at.column,
              row: at.row - entry.at.row,
            });
          }
        });
    });

    // `NOW` reads the moment of the edit, in days since 1899-12-30 local time
    const moment = new Date();
    this.settings = Object.assign({}, evaluator.settings, {
      now:
        (moment.getTime() - moment.getTimezoneOffset() * 60000) / 86400000 +
        25569,
    });
    this.source = {
      name: (name, at) => expressionOf(names, name, at),
      sheet: (name) =>
        name.toLowerCase() === evaluator.name ? sheet.id : null,
      cell: (at, column, row) => this.read(at, column, row),
      extent: () => this.wholeExtent(),
    };

    const iteration = evaluator.settings.iteration;
    this.computation = new Computation<MovedReader>(
      entries,
      {
        evaluate: (entry) =>
          this.evaluate(entry.formula, entry.at.column, entry.at.row),
        evaluateArray: (entry) =>
          this.evaluateArray(entry.formula, entry.at.column, entry.at.row),
        // an ods write drops the result of what an edit reaches, so a save
        // starts from 0
        held: (entry) =>
          evaluator.syntax === "opendocument"
            ? { type: "empty" }
            : evaluator.toFormula(
                computed.has(entry.cell)
                  ? computed.get(entry.cell)!
                  : sheet.shownValue(entry.cell, entry.at.column, entry.at.row),
              ),
      },
      iteration
        ? {
            steps: iteration.steps,
            difference: iteration.difference,
            // LibreOffice states `Err:523` past the steps, and Excel keeps
            // the last
            keepsLast: evaluator.settings.dialect !== "libreoffice",
          }
        : null,
    );
  }

  private evaluate(
    formula: string | null,
    column: number,
    row: number,
  ): FormulaResult | null {
    if (formula === null) {
      return null;
    }
    return this.evaluator.module!.evaluate(
      formula,
      this.evaluator.syntax,
      this.sheet.id,
      column,
      row,
      this.settings,
      this.source,
    );
  }

  // `{columns, rows, cells}` for the range an array formula fills
  private evaluateArray(
    formula: string | null,
    column: number,
    row: number,
  ): FormulaMatrix | null {
    if (formula === null) {
      return null;
    }
    return this.evaluator.module!.evaluateArray(
      formula,
      this.evaluator.syntax,
      this.sheet.id,
      column,
      row,
      this.settings,
      this.source,
    );
  }

  /// What a formula reads of a cell; null where the page cannot tell.
  private read(at: number, column: number, row: number): FormulaResult | null {
    if (at !== this.sheet.id) {
      return null;
    }
    const cell = this.sheet.api.cellAt(column, row);
    if (cell === null) {
      // the page shows all of the sheet, or not what lies past the cut
      return this.sheet.cut === null ? { type: "empty" } : null;
    }
    const position = this.sheet.api.positionOf(cell)!;
    if (position.column !== column || position.row !== row) {
      return { type: "empty" };
    }
    const entry = this.byCell.get(cell);
    const held =
      entry === undefined ? undefined : this.computation.iterating(entry);
    if (held !== undefined) {
      return held;
    }
    let owner = this.owners.get(cell);
    if (owner === undefined && entry !== undefined && entry.array !== null) {
      owner = { entry, column: 0, row: 0 };
    }
    if (owner !== undefined && owner.entry.marked) {
      const array = this.computation.resultOf(
        owner.entry,
      ) as FormulaMatrix | null;
      return array === null ? null : spread(array, owner.column, owner.row);
    }
    if (entry !== undefined && entry.marked) {
      return this.computation.resultOf(entry) as FormulaResult | null;
    }
    const shown = this.sheet.shownValue(cell, column, row);
    if (cell.hasAttribute("data-odr-formula") && shown.type === "empty") {
      // a formula without a result, which the file left to a reader
      return this.computation.nested(() =>
        this.evaluate(
          entry !== undefined
            ? entry.formula
            : cell.getAttribute("data-odr-formula"),
          column,
          row,
        ),
      );
    }
    return this.evaluator.toFormula(shown);
  }

  private wholeExtent(): SheetExtent {
    const cut = this.sheet.cut;
    if (cut !== null) {
      return { columns: cut.columns, rows: cut.rows };
    }
    if (this.extent === null) {
      const extent = { columns: 0, rows: 0 };
      this.sheet.table.querySelectorAll("td").forEach((cell) => {
        const at = this.sheet.api.positionOf(cell);
        if (at !== null) {
          extent.rows = Math.max(extent.rows, at.row + 1);
          extent.columns = Math.max(extent.columns, at.column + 1);
        }
      });
      this.extent = extent;
    }
    return this.extent;
  }
}
