// The formula cells of a sheet: read off the page, moved and marked by the
// log, and shown with what they compute, or as stale.

import type { CellPosition } from "../../page-api";
import { odr } from "../odr.ts";
import type { CellValue, FormulaMatrix, FormulaResult } from "../odr.ts";
import type { EditedSheet } from "./edited-sheet.ts";
import { evaluate } from "./evaluation.ts";
import { evaluatorOf } from "./evaluator.ts";
import type { SheetEvaluator } from "./evaluator.ts";
import type { SheetLog } from "./log.ts";
import { arrayOf, positionsOf, spread } from "./ranges.ts";
import { boxesOf, markDependents, movedReaders } from "./readers.ts";
import type { MovedReader, Reader } from "./readers.ts";

export class Formulas {
  /// Null where the page carries none, or it does not run.
  evaluator: SheetEvaluator | null;
  /// The formula cells a result went into, with what they showed before.
  readonly computed = new Map<HTMLTableCellElement, CellValue>();
  private readonly sheet: EditedSheet;
  private readonly log: SheetLog;
  private loading: Promise<boolean> | null = null;
  /// What each formula cell reads, off `data-odr-reads`. Only the rectangles
  /// in this sheet, because an edit here names a position in it.
  private readers: Reader[] | null = null;
  private stale: HTMLTableCellElement[] = [];
  private staleKey = "";

  constructor(sheet: EditedSheet, log: SheetLog) {
    this.sheet = sheet;
    this.log = log;
    this.evaluator = evaluatorOf(sheet);
  }

  /// The evaluator once it computes, else null.
  ready() {
    return this.evaluator !== null && this.evaluator.module !== null
      ? this.evaluator
      : null;
  }

  /// Loads the evaluator once. Resolves to whether the page computes.
  load(): Promise<boolean> {
    const evaluator = this.evaluator;
    if (evaluator === null) {
      return Promise.resolve(false);
    }
    if (this.loading === null) {
      // one evaluator for every sheet of the page, and for the stream
      this.loading = odr.editing.module()!.then(
        (module) => {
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
    }
    return this.loading;
  }

  /// What the boolean cells of the page show, true first, empty where none
  /// does: the file spelled them in the language of whoever saved it.
  private shownBooleanWords() {
    const shown = ["", ""];
    this.sheet.table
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
  private readerOf(cell: HTMLTableCellElement): Reader | null {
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
      reads: boxesOf(stated || "", this.sheet.id),
    };
  }

  /// The formula cells as the page held them ahead of the log, read once.
  readersOf() {
    if (this.readers !== null) {
      return this.readers;
    }
    const readers: Reader[] = [];
    const cells = this.sheet.table.querySelectorAll<HTMLTableCellElement>(
      "td[data-odr-formula]",
    );
    for (let i = 0; i < cells.length; ++i) {
      const entry = this.readerOf(cells[i]);
      if (entry !== null) {
        readers.push(entry);
      }
    }
    this.readers = readers;
    return readers;
  }

  /// The formula cells as @p ops, by default the log, leave them.
  moved(ops = this.log.coalesced()) {
    return movedReaders(this.readersOf(), ops, this.log.written, this.sheet.id);
  }

  /// The formula of @p entry after its row and column ops, null where the
  /// page cannot move it. The ops wait in the entry until the module loads.
  private movedFormula(entry: Reader) {
    const evaluator = this.evaluator;
    return entry.moves.reduce<string | null>(
      (formula, op) =>
        evaluator === null ? null : evaluator.moved(formula, op),
      entry.formula,
    );
  }

  /// Follows a save, which takes the log away.
  committed() {
    // what the formula cells and the names read, where the saved rows put it
    this.readers = this.moved();
    if (this.evaluator !== null) {
      this.evaluator.saved(this.log.coalesced());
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
        this.sheet.shownValue(entry.cell, entry.at.column, entry.at.row),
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

  /// The marks follow the log, not the last write, so an undo takes back what
  /// it made stale and a save clears them with the log. A formula cell
  /// reading a marked one is marked too. Where the page computes, a marked
  /// cell shows its result instead, and only one without an answer is stale.
  repaint() {
    const ops = this.log.coalesced();
    const entries = this.moved(ops);
    markDependents(entries);

    for (let j = 0; j < this.stale.length; ++j) {
      this.stale[j].classList.remove("odr-sheet-stale");
    }
    this.stale = [];

    const marked = entries.filter((entry) => entry.marked);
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
    const evaluator = odr.editing.scope() !== "paragraph" ? this.ready() : null;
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
          evaluator.namesAfter(ops),
        );
      } catch (e) {
        // a trap can leave the module's memory broken, so it computes no more
        this.evaluator = null;
      }
    }
    const shown = new Set<HTMLTableCellElement>();
    const cells: CellPosition[] = [];
    marked.forEach((entry) => {
      const result = answers.get(entry);
      positionsOf(entry).forEach((at) => {
        const cell = this.sheet.api.cellAt(at.column, at.row);
        if (cell === null) {
          return;
        }
        const element =
          result === undefined || result === null
            ? null
            : entry.array === null
              ? (result as FormulaResult)
              : spread(
                  result as FormulaMatrix,
                  at.column - entry.at.column,
                  at.row - entry.at.row,
                );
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

    // A host hears when the set moved, not on every keystroke.
    const key = cells.map((at) => `${at.column}:${at.row}`).join(" ");
    if (key !== this.staleKey) {
      this.staleKey = key;
      odr.editing.stale({ sheet: this.sheet.index, cells });
    }
  }
}
