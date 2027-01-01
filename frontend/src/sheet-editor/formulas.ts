// The formula cells of a sheet: read off the page, moved and marked by the
// log, and shown with what they compute, or as stale.

import type { CellPosition } from "../../page-api";
import type { CellValue, Op } from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import { evaluate } from "./evaluation.ts";
import { evaluatorOf } from "./evaluator.ts";
import type { SheetEvaluator } from "./evaluator.ts";
import type { SheetLog } from "./log.ts";
import { arrayOf, positionsOf } from "./ranges.ts";
import { boxesOf, markDependents, movedFormulaCells } from "./formula-cells.ts";
import type { FormulaCell, LinkedSheet } from "./formula-cells.ts";

/// A sheet as its log leaves it, and the log.
interface LoggedSheet extends LinkedSheet {
  ops: Op[];
}

export class Formulas {
  /// Null where the page carries none, or it does not run.
  evaluator: SheetEvaluator | null;
  /// The formula cells a result went into, with what they showed before.
  readonly computed = new Map<HTMLTableCellElement, CellValue>();
  private readonly sheet: EditedSheet;
  private readonly log: SheetLog;
  private loading: Promise<boolean> | null = null;
  /// What each formula cell reads, off `data-odr-reads`.
  private cells: FormulaCell[] | null = null;
  private stale: HTMLTableCellElement[] = [];
  private staleKey = "";
  /// The formula cells marked the last time, by an edit of another sheet too.
  private marked = new Set<HTMLTableCellElement>();

  constructor(sheet: EditedSheet, log: SheetLog) {
    this.sheet = sheet;
    this.log = log;
    this.evaluator = evaluatorOf(sheet);
  }

  /// The evaluator once it computes, else null.
  ready() {
    return this.evaluator?.module ? this.evaluator : null;
  }

  /// Loads the evaluator once. Resolves to whether the page computes.
  load(): Promise<boolean> {
    const evaluator = this.evaluator;
    if (evaluator === null) {
      return Promise.resolve(false);
    }
    // one evaluator for every sheet of the page, and for the stream
    this.loading ??= this.sheet.editing.module()!.then(
      (module) => {
        if (this.sheet.page.context.ended) {
          return false;
        }
        // nothing is computed yet, so the cells show what the file wrote
        evaluator.loaded(module, this.shownBooleanWords());
        this.repaint();
        return true;
      },
      () => {
        this.evaluator = null;
        return false;
      },
    );
    return this.loading;
  }

  /// What the boolean cells of the page show, true first, empty where none
  /// does: the file spelled them in the language of whoever saved it.
  private shownBooleanWords() {
    const shown = ["", ""];
    this.sheet.element
      .querySelectorAll('td[data-odr-type="boolean"]')
      .forEach((cell) => {
        const i = cell.getAttribute("data-odr-value") === "1" ? 0 : 1;
        if (shown[i] === "") {
          shown[i] = cell.textContent.trim();
        }
      });
    return shown;
  }

  /// Every formula, including one with no reads: ROW() and COLUMN() still
  /// change when their own cell moves.
  private formulaCellOf(cell: HTMLTableCellElement): FormulaCell | null {
    const at = this.sheet.api.positionOf(cell);
    const stated = cell.getAttribute("data-odr-reads");
    const array = arrayOf(cell);
    if (at === null || !cell.hasAttribute("data-odr-formula")) {
      return null;
    }
    return {
      cell,
      formula: cell.getAttribute("data-odr-formula"),
      moves: [],
      array,
      at,
      ...boxesOf(stated || "", this.sheet.id),
    };
  }

  /// The formula cells as the page held them ahead of the log, read once.
  formulaCells() {
    if (this.cells !== null) {
      return this.cells;
    }
    const cells: FormulaCell[] = [];
    const stated = this.sheet.element.querySelectorAll<HTMLTableCellElement>(
      "td[data-odr-formula]",
    );
    for (const cell of stated) {
      const entry = this.formulaCellOf(cell);
      if (entry !== null) {
        cells.push(entry);
      }
    }
    this.cells = cells;
    return cells;
  }

  /// The formula cells as @p ops, by default the log, leave them.
  moved(ops = this.log.coalesced()) {
    return movedFormulaCells(
      this.formulaCells(),
      ops,
      this.log.written,
      this.sheet.id,
    );
  }

  /// The formula of @p entry after its row and column ops, null where the
  /// page cannot move it. The ops wait in the entry until the module loads.
  private movedFormula(entry: FormulaCell) {
    const evaluator = this.evaluator;
    return entry.moves.reduce<string | null>(
      (formula, op) =>
        evaluator === null ? null : evaluator.moved(formula, op),
      entry.formula,
    );
  }

  /// Follows a save, which takes the log away.
  committed() {
    const ops = this.log.coalesced();
    // what the formula cells and the names read, where the saved rows put it
    this.cells = this.moved(ops);
    if (this.evaluator !== null) {
      this.evaluator.saved(ops);
    }
    // the results shown are the ones the save wrote
    this.computed.clear();
  }

  private showResult(
    entry: { cell: HTMLTableCellElement; at: CellPosition },
    value: CellValue,
  ) {
    if (!this.computed.has(entry.cell)) {
      this.computed.set(
        entry.cell,
        this.sheet.api.shownAt(entry.at.column, entry.at.row)!,
      );
    }
    this.sheet.api.showValue(entry.at.column, entry.at.row, value);
  }

  /// Puts back what the cells showed, where no result stands in for it now.
  private restoreComputed(kept: Set<HTMLTableCellElement>) {
    this.computed.forEach((before, cell) => {
      if (kept.has(cell)) {
        return;
      }
      const at = this.sheet.api.positionOf(cell);
      // an undo may bring a deleted cell back
      if (at !== null) {
        this.sheet.api.showValue(at.column, at.row, before);
        this.computed.delete(cell);
      }
    });
  }

  clearStale() {
    this.stale.forEach((cell) => cell.classList.remove("odr-sheet-stale"));
    this.stale = [];
  }

  /// The sheet as the log leaves it, for `markLinked`, and the log.
  linked(): LoggedSheet {
    const ops = this.log.coalesced();
    return {
      ops,
      id: this.sheet.id,
      written: ops
        .filter((op) => op.op === "setCell")
        .map((op) => ({ column: op.column, row: op.row })),
      entries: this.moved(ops),
    };
  }

  /// The marks follow the log, not the last write, so an undo takes back what
  /// it made stale and a save clears them with the log. A formula cell
  /// reading a marked one is marked too. Where the page computes, a marked
  /// cell shows its result instead, and only one without an answer is stale, as
  /// one that reads another sheet. @p given comes marked; without it, the log
  /// has not moved since.
  repaint(given?: LoggedSheet) {
    const linked = given ?? this.linked();
    const entries = linked.entries;
    if (given === undefined) {
      entries.forEach((entry) => {
        entry.marked ||= this.marked.has(entry.cell);
      });
      markDependents(entries);
    }

    this.clearStale();

    const marked = entries.filter((entry) => entry.marked);
    this.marked = new Set(marked.map((entry) => entry.cell));
    if (marked.length > 0) {
      this.load();
    }
    // the page opens and computes a formula as the edits moved it
    entries.forEach((entry) => {
      entry.formula = this.movedFormula(entry);
      if (
        entry.formula !== null &&
        entry.formula !== entry.cell.getAttribute("data-odr-formula")
      ) {
        entry.cell.setAttribute("data-odr-formula", entry.formula);
      }
    });
    // the `paragraph` scope leaves the results to the save
    const evaluator =
      this.sheet.mode.scope() !== "paragraph" ? this.ready() : null;
    // the results go in after every cell is computed, so none reads another
    // one's new text
    let answers: ReturnType<typeof evaluate> = new Map();
    if (evaluator !== null) {
      try {
        answers = evaluate(
          this.sheet,
          evaluator,
          this.computed,
          entries,
          evaluator.namesAfter(linked.ops),
        );
      } catch {
        // a trap can leave the module's memory broken, so it computes no more
        this.evaluator = null;
      }
    }
    const shown = new Set<HTMLTableCellElement>();
    const cells: CellPosition[] = [];
    // one layout for all of them, not one each
    this.sheet.api.together(() => {
      marked.forEach((entry) => {
        const results = answers.get(entry);
        positionsOf(entry).forEach((at, i) => {
          const cell = this.sheet.api.cellAt(at.column, at.row);
          if (cell === null) {
            return;
          }
          const element = results?.[i] ?? null;
          const value =
            element === null ? null : evaluator!.toShown(cell, element);
          if (value !== null) {
            this.showResult({ cell, at }, value);
            shown.add(cell);
            return;
          }
          cell.classList.add("odr-sheet-stale");
          this.stale.push(cell);
          cells.push({ column: at.column, row: at.row });
        });
      });
      this.restoreComputed(shown);
    });

    // A host hears when the set moved, not on every keystroke.
    const key = cells.map((at) => `${at.column}:${at.row}`).join(" ");
    if (key !== this.staleKey) {
      this.staleKey = key;
      this.sheet.editing.stale({ sheet: this.sheet.index, cells });
    }
  }
}
