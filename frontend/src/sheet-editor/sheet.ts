// The editor of one sheet: the cell overlay, the locks, the `setCell` and
// `setCellStyle` ops. `start.js` binds one to every sheet of the page
// and keeps what they share.

import type {
  CellPosition,
  CellSelection,
  EditRefusedReason,
  ElementId,
  FormatStyle,
  SheetOptions,
  ToggleProperty,
} from "../../page-api";
import { odr } from "../odr.ts";
import type {
  CellValue,
  ColumnSlice,
  FormulaMatrix,
  FormulaName,
  FormulaResult,
  FormulaSettings,
  FormulaSource,
  MadeCells,
  Op,
  OutlineBox,
  PageModule,
  Refusal,
  RowRun,
  SelectedCell,
  SentLog,
  Sheet,
  SheetExtent,
  ShownSelection,
  TakenRows,
} from "../odr.ts";
import {
  parse,
  spell,
  localized,
  delocalized,
  same,
  fromValue,
  formulaOf,
  styles,
} from "./values.ts";
import type { CellFormula, WrittenValue } from "./values.ts";
import {
  STYLE_OPS,
  STRUCTURE_OPS,
  overlaps,
  statedName,
  bound,
  arrayOf,
  positionsOf,
  spread,
  readsAny,
  movedIndex,
  movedSpan,
  NESTING,
  inOrder,
  cyclesOf,
  difference,
} from "./ranges.ts";
import type { Axis, CellBox, MovedReader, Reader } from "./ranges.ts";
import {
  setAttribute,
  TOGGLES,
  KEYS,
  styleOf,
  internedColors,
  statedColor,
  snapshot,
  restore,
  paintCell,
  valid,
  runsOf,
} from "./styles.ts";
import type { CellStyle, SheetToggle, StyledNode } from "./styles.ts";

/// An edit on the undo history, on the sheet of `table`, or on the sheets
/// themselves where that is null.
export interface HistoryEntry {
  sheet: number;
  table: HTMLElement | null;
  ops: Op[];
  /// Runs an undo or a redo.
  replay(move: () => void): void;
  undo(): void;
  redo(): void;
}

/// A drawn line that was taken, and where it stood.
export interface ErasedStroke {
  frame: HTMLElement;
  layer: HTMLElement;
  next: Node | null;
}

/// What the editors of a page share. See `start.ts`.
export interface Shared {
  history: HistoryEntry[];
  undone: HistoryEntry[];
  floor: number;
  readonly sent: SentLog;
  connected: boolean;
  remote: boolean;
  readonly partial: WeakSet<Op>;
  client: number;
  lastMinted: number;
  readonly erased: Map<ElementId, ErasedStroke>;
  isStrokeOp(op: Op): boolean;
  formulaModule(): Promise<PageModule>;
  record(entry: HistoryEntry): void;
  captureFormulas(): void;
  repaint(): void;
}

/// Resumes an editor past the ops that ran, null for ones not known.
export type Resume = (ops: Op[] | null) => void;

/// The editor of one sheet.
export interface SheetEditor {
  readonly sheet: Sheet;
  index(): number;
  place(index: number): void;
  finish(): void;
  pending(): Op[];
  takeGiven(): void;
  suspend(moves: boolean): Resume;
  apply(op: Op): boolean;
  presence(): CellSelection | null;
  resolveSelection(selection: CellSelection): ShownSelection;
  close(): void;
  coalesced(all?: boolean): Op[];
  captureFormulas(): void;
  loadFormulas(): Promise<boolean>;
  setOptions(value: Partial<SheetOptions> | null): void;
  getOptions(): SheetOptions;
  lockAt(column: number, row: number): EditRefusedReason | null;
  refuseAt(column: number, row: number): boolean;
  editAt(column: number, row: number): boolean;
  format(style: FormatStyle): boolean;
  toggle(property: ToggleProperty): boolean;
  insertRows(where?: "above" | "below"): boolean;
  deleteRows(): boolean;
  insertColumns(where?: "left" | "right"): boolean;
  deleteColumns(): boolean;
  enable(): void;
  committed(): void;
  repaint(): void;
}

/// A change already on the page.
interface Step {
  op: Op;
  undo(): void;
  redo(): void;
}

interface Formulas {
  syntax: string;
  settings: FormulaSettings;
  names: FormulaName[];
  savedMoves: Op[];
  locale: string;
  booleanWords: [string, string] | null;
  name: string;
  module: PageModule | null;
  loading: Promise<boolean> | null;
}

type Refuse = (reason: EditRefusedReason, column: number, row: number) => void;

export function bindEditor(table: HTMLElement, shared: Shared): SheetEditor {
  // this sheet's part of `spreadsheet.js`
  const sheetApi = odr.sheetFor(table)!;

  // where the sheet is among the sheets, which an op names
  let sheet = Number(table.getAttribute("data-odr-sheet") || 0);
  // what the rendered reads and names call it, wherever it moves
  const sheetId = sheet;
  // The extent of the whole sheet, stated only where the page renders less.
  const cut = (function () {
    const stated = table.getAttribute("data-odr-cut");
    if (stated === null) {
      return null;
    }
    const extent = stated.split(",").map(Number);
    return { columns: extent[0], rows: extent[1] };
  })();

  let outlined: HTMLElement | null = null;
  let outlinedTimer = 0;

  /// The outline a refusal paints, so a host wiring nothing is not silent.
  function outline(cell: HTMLElement | null) {
    if (outlined !== null) {
      outlined.classList.remove("odr-sheet-refused");
    }
    window.clearTimeout(outlinedTimer);
    outlined = cell;
    if (cell === null) {
      return;
    }
    cell.classList.add("odr-sheet-refused");
    outlinedTimer = window.setTimeout(() => {
      cell.classList.remove("odr-sheet-refused");
      outlined = null;
    }, 700);
  }

  /// The outline answers every tap; `odr.editing` drops the repeated event.
  function refuse(reason: EditRefusedReason, column: number, row: number) {
    outline(sheetApi.cellAt(column, row));
    odr.editing.refuse(reason, { sheet, column, row });
  }

  /// Refuses a move to a position the sheet has and the page does not.
  function refuseCut(column: number, row: number) {
    if (
      cut !== null &&
      column >= 0 &&
      row >= 0 &&
      column < cut.columns &&
      row < cut.rows &&
      sheetApi.cellAt(column, row) === null
    ) {
      odr.editing.refuse("sheetCut", {
        sheet,
        column,
        row,
        columns: cut.columns,
        rows: cut.rows,
      });
    }
  }

  let overlay: HTMLTextAreaElement | null = null;
  /// The rows and columns an edit past the content made for its cell, until
  /// a write takes them into its history or the edit ends without one.
  let created: MadeCells | null = null;
  let editingAt: CellPosition | null = null;
  /// What the editor opened with, null where that was typed.
  let opened: string | null = null;
  /// The value of the open editor as `pending` last gave it out, and its text.
  let given: { text: string; value: WrittenValue } | null = null;

  /// @p op, noted as partial unless its `from` is the @p whole of what it
  /// replaced.
  function noted(op: Op, whole: boolean) {
    if (!whole) {
      shared.partial.add(op);
    }
    return op;
  }

  /// Coalesces values and style keys by position, with later writes winning.
  /// Overlapping style operations and structural edits are merge barriers.
  /// With @p all, the wire operations. Otherwise this sheet's operations
  /// and the other sheets' reference moves, tagged with their stable names.
  function coalesced(all?: boolean) {
    const result: Op[] = [];
    const byKey = new Map<string, number>();
    for (let i = 0; i < shared.history.length; ++i) {
      const otherSheet = shared.history[i].table !== table;
      const ops = shared.history[i].ops;
      for (let j = 0; j < ops.length; ++j) {
        let op = ops[j];
        if (shared.isStrokeOp(op)) {
          // no cell reads a drawing
          if (all) {
            result.push(op);
          }
          continue;
        }
        const structure = STRUCTURE_OPS[op.op] !== undefined;
        if (!all && otherSheet && !structure) {
          continue;
        }
        if (!all && structure) {
          op = Object.assign({}, op, {
            sheetName: statedName(shared.history[i].table!),
            otherSheet,
          });
        }
        if (structure || /Sheet$/.test(op.op)) {
          byKey.clear();
          result.push(op);
          continue;
        }
        const key = `${op.op}:${op.sheet}:${op.column}:${op.row}`;
        const at = byKey.get(key);
        const styles = STYLE_OPS.indexOf(op.op) !== -1;
        if (at === undefined) {
          byKey.set(key, result.length);
          result.push(op);
        } else if (styles) {
          result[at] = Object.assign({}, op, {
            from: Object.assign({}, op.from, result[at].from),
            style: Object.assign({}, result[at].style, op.style),
          });
        } else {
          // the first write's `from`, as the cell held it before the log
          const folded = Object.assign({}, op, { from: result[at].from });
          if (written.has(op)) {
            written.set(folded, written.get(op)!);
          }
          result[at] = folded;
        }
        if (styles) {
          byKey.forEach((index, other) => {
            const earlier = result[index];
            if (
              other !== key &&
              STYLE_OPS.indexOf(earlier.op) !== -1 &&
              overlaps(earlier, op)
            ) {
              byKey.delete(other);
            }
          });
        }
      }
    }
    return result;
  }

  /// An undo and a redo are the same move on the page; the log tells them
  /// apart.
  function replay(move: () => void) {
    close();
    move();
    shared.repaint();
    odr.editing.changed();
    reportSelection(true);
  }

  function valueBefore(column: number, row: number) {
    return fromValue(
      sheetApi.valueAt(column, row)!,
      formulaOf(sheetApi.cellAt(column, row)!),
    );
  }

  /// Whether the cell at a position holds @p value already.
  function holds(column: number, row: number, value: WrittenValue) {
    const formula = formulaOf(sheetApi.cellAt(column, row)!).formula;
    return value.type === "formula"
      ? formula === value.formula
      : formula === null && same(sheetApi.valueAt(column, row)!, value);
  }

  /// Writes @p value at a position as one step. False where that changes
  /// nothing.
  function write(
    column: number,
    row: number,
    value: WrittenValue,
    made?: MadeCells | null,
  ) {
    const step = change(column, row, value, made);
    if (step !== null) {
      recordSteps([step]);
    }
    return step !== null;
  }

  /// Joins what is already on the page to the log as one entry.
  function recordOps(ops: Op[], undo: () => void, redo: () => void) {
    shared.record({
      sheet,
      table,
      replay,
      ops,
      undo,
      redo,
    });
    shared.repaint();
    odr.editing.changed();
  }

  /// Joins @p steps, already on the page, to the log as one.
  function recordSteps(steps: Step[]) {
    recordOps(
      steps.map((step) => step.op),
      () => {
        sheetApi.together(() => {
          steps
            .slice()
            .reverse()
            .forEach((step) => {
              step.undo();
            });
        });
      },
      () => {
        sheetApi.together(() => {
          steps.forEach((step) => {
            step.redo();
          });
        });
      },
    );
  }

  /// Shows @p value at a position. The step it is, with the value it replaced
  /// in its op; null where nothing changes. A formula value states its
  /// expression in the syntax of the file, and shows nothing until it is
  /// computed. The rows and columns @p made for the cell go with its undo.
  function change(
    column: number,
    row: number,
    value: WrittenValue,
    made?: MadeCells | null,
  ): Step | null {
    const cell = sheetApi.cellAt(column, row);
    const before = sheetApi.valueAt(column, row);
    if (cell === null || before === null || holds(column, row, value)) {
      return null;
    }
    // the log replays from the formulas the file states
    readersOf();
    const formulaBefore = formulaOf(cell);
    const formula: CellFormula =
      value.type === "formula"
        ? {
            formula: value.formula,
            reads: formulas!.module!.reads(
              value.formula,
              formulas!.syntax,
              sheetId,
              formulas!.name,
              namesAfter(coalesced()),
            ),
          }
        : { formula: null, reads: null };
    const shownBefore = shownValue(cell, column, row);
    const shown: CellValue =
      value.type === "formula" ? { type: "empty" } : value;
    const computedBefore = computed.get(cell);

    // what a repaint computes for the cell, and what an undo puts back
    function apply(
      state: CellFormula,
      show: CellValue,
      result: CellValue | undefined,
    ) {
      if (!sheetApi.showValue(column, row, show)) {
        return false;
      }
      setAttribute(cell!, "data-odr-formula", state.formula);
      setAttribute(cell!, "data-odr-reads", state.reads);
      if (result === undefined) {
        computed.delete(cell!);
      } else {
        computed.set(cell!, result);
      }
      return true;
    }

    if (!apply(formula, shown, undefined)) {
      return null;
    }
    const op = noted(
      {
        op: "setCell",
        sheet,
        column,
        row,
        from: fromValue(before, formulaBefore),
        value,
      },
      // `setCell` states no boolean and no error
      formulaBefore.formula !== null || shownBefore.type === before.type,
    );
    if (formula.formula !== null) {
      written.set(op, { cell, reads: formula.reads });
    }
    return {
      op,
      undo() {
        apply(formulaBefore, shownBefore, computedBefore);
        if (made) {
          sheetApi.unmaterialize(made);
        }
      },
      redo() {
        if (made) {
          sheetApi.rematerialize(made);
        }
        apply(formula, shown, undefined);
      },
    };
  }

  /// Empties the selected cells as one step. A lock on one refuses them all.
  function clearCells() {
    const cells = sheetApi.selectedCells();
    const refused = cells.some((at) => refuseAt(at.column, at.row));
    const steps: Step[] = [];
    sheetApi.together(() => {
      (refused ? [] : cells).forEach((at) => {
        const step = change(at.column, at.row, { type: "empty" });
        if (step !== null) {
          steps.push(step);
        }
      });
    });
    if (steps.length > 0) {
      recordSteps(steps);
    }
  }

  /// What each formula cell reads, off `data-odr-reads`. Only the rectangles
  /// in this sheet, because an edit here names a position in it.
  let readers: Reader[] | null = null;

  /// The boxes of `data-odr-reads` @p stated that lie in this sheet.
  function boxesOf(stated: string) {
    const boxes: CellBox[] = [];
    const groups = stated === "" ? [] : stated.split(" ");
    for (let j = 0; j < groups.length; ++j) {
      const parts = groups[j].split(",");
      if (parts.length === 5 && Number(parts[0]) === sheetId) {
        boxes.push([
          bound(parts[1]),
          bound(parts[2]),
          bound(parts[3]),
          bound(parts[4]),
        ]);
      }
    }
    return boxes;
  }

  /// Every formula, including one with no reads: ROW() and COLUMN() still
  /// change when their own cell moves.
  function readerOf(cell: HTMLTableCellElement): Reader | null {
    const at = sheetApi.positionOf(cell);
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
      reads: boxesOf(stated || ""),
    };
  }

  function readersOf() {
    if (readers !== null) {
      return readers;
    }
    readers = [];
    const cells = table.querySelectorAll<HTMLTableCellElement>(
      "td[data-odr-formula]",
    );
    for (let i = 0; i < cells.length; ++i) {
      const entry = readerOf(cells[i]);
      if (entry !== null) {
        readers.push(entry);
      }
    }
    return readers;
  }

  /// The cell a `setCell` op of a formula wrote, and what the formula reads
  /// there, so the log can replay it.
  const written = new WeakMap<
    Op,
    { cell: HTMLTableCellElement; reads: string | null }
  >();

  const movedFormulas = new Map<string, string | null>();

  /// @p formula after the row or column op @p op, null where the page cannot
  /// move it. A reference that names no sheet is on @p own, this sheet where
  /// it is left out, and on none where it is null.
  function moved(
    formula: string | null,
    op: Op,
    own?: string | null,
  ): string | null {
    if (formula === null || formulas === null || formulas.module === null) {
      return null;
    }
    // spelled as `op.sheetName` is: the module folds the case of ASCII alone
    const on = own === undefined ? statedName(table) : own;
    const key = JSON.stringify([formula, on, op]);
    if (!movedFormulas.has(key)) {
      movedFormulas.set(
        key,
        formulas.module.move(formula, formulas.syntax, op.sheetName, op, on),
      );
    }
    return movedFormulas.get(key)!;
  }

  /// The formula of @p entry after its row and column ops, null where the
  /// page cannot move it. The ops wait in the entry until the module loads.
  function movedFormula(entry: Reader) {
    return entry.moves.reduce<string | null>(
      (formula, op) => moved(formula, op),
      entry.formula,
    );
  }

  /// The names a formula here reads, as the row and column ops of the saves
  /// and of @p ops moved them.
  function namesAfter(ops: Op[]): FormulaName[] {
    const all = formulas!.savedMoves.concat(ops);
    return formulas!.names.map((name) => {
      let expression = name.expression;
      all.forEach((op) => {
        if (STRUCTURE_OPS[op.op] !== undefined) {
          expression = moved(
            expression,
            op,
            name.sheet === null ? null : undefined,
          );
        }
      });
      return { name: name.name, sheet: name.sheet, expression };
    });
  }

  /// Moves formula positions and dependencies through @p ops, marking changed
  /// inputs and omitting deleted cells.
  function walk(ops: Op[]): MovedReader[] {
    let entries = readersOf().map((entry): MovedReader => ({
      cell: entry.cell,
      formula: entry.formula,
      moves: entry.moves.slice(),
      array: entry.array,
      at: { column: entry.at.column, row: entry.at.row },
      reads: entry.reads.map((box) => box.slice() as CellBox),
      marked: false,
    }));
    ops.forEach((op) => {
      if (op.op === "setCell") {
        entries = entries.filter((entry) => {
          entry.marked =
            entry.marked || readsAny(entry, [op as Op & CellPosition]);
          return entry.at.column !== op.column || entry.at.row !== op.row;
        });
        // a formula written into the cell is new, so it computes too
        const typed = written.get(op);
        if (typed !== undefined) {
          entries.push({
            cell: typed.cell,
            formula: op.value.formula,
            moves: [],
            array: null,
            at: { column: op.column, row: op.row },
            reads: boxesOf(typed.reads || ""),
            marked: true,
          });
        }
        return;
      }
      const axis = STRUCTURE_OPS[op.op];
      if (axis === undefined) {
        return;
      }
      // a box is [first column, last column, first row, last row]
      const low = axis === "row" ? 2 : 0;
      entries = entries.filter((entry) => {
        // As in native recalculation: position-sensitive formulas can change
        // even when the values they read do not.
        entry.marked = true;
        entry.moves.push(op);
        if (op.otherSheet) {
          return true;
        }
        entry.at[axis] = movedIndex(op, entry.at[axis])!;
        entry.reads = entry.reads
          .map((box) => {
            const span = movedSpan(op, box[low], box[low + 1]);
            if (span === null) {
              return null;
            }
            const moved = box.slice() as CellBox;
            moved[low] = span[0];
            moved[low + 1] = span[1];
            return moved;
          })
          .filter((box) => box !== null);
        return entry.at[axis] !== null;
      });
    });
    return entries;
  }

  /// What the boolean cells of the page show, true first, empty where none
  /// does: the file spelled them in the language of whoever saved it.
  function shownBooleanWords() {
    const shown = ["", ""];
    table.querySelectorAll('td[data-odr-type="boolean"]').forEach((cell) => {
      const i = cell.getAttribute("data-odr-value") === "1" ? 0 : 1;
      if (shown[i] === "") {
        shown[i] = cell.textContent.trim();
      }
    });
    return shown;
  }

  /// The evaluator of `wasm/page`, where the page carries one: `<body>`
  /// states the syntax and the settings it computes with. `module` is null
  /// until it has loaded.
  let formulas = (function (): Formulas | null {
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
    return {
      syntax,
      settings,
      // the names of the whole document, and the ones local to this sheet
      names: names
        .filter((name) => name.sheet === null || name.sheet === sheetId)
        .map((name) => ({
          name: name.name.toLowerCase(),
          sheet: name.sheet,
          expression: name.expression,
        })),
      // the row and column ops of the saves, which wait for the module
      savedMoves: [],
      locale: document.body.getAttribute("data-odr-locale") || "",
      booleanWords: null,
      name: statedName(table).toLowerCase(),
      module: null,
      loading: null,
    };
  })();

  /// Loads the evaluator once. Resolves to whether the page computes.
  function loadFormulas() {
    if (formulas === null) {
      return Promise.resolve(false);
    }
    if (formulas.loading === null) {
      formulas.loading = shared.formulaModule().then(
        (module) => {
          formulas!.module = module;
          // nothing is computed yet, so the cells show what the file wrote
          const shown = shownBooleanWords();
          formulas!.booleanWords = module.booleanWords(
            formulas!.locale,
            shown[0],
            shown[1],
          );
          repaintStale();
          return true;
        },
        () => {
          formulas = null;
          return false;
        },
      );
    }
    return formulas.loading;
  }

  /// What a cell holds as the evaluator reads it, from what the page shows.
  function shownValue(cell: Element, column: number, row: number): CellValue {
    const type = cell.getAttribute("data-odr-type");
    const value = sheetApi.valueAt(column, row)!;
    if (type === "boolean") {
      return {
        type: "boolean",
        number: cell.getAttribute("data-odr-value") === "1" ? 1 : 0,
        text: value.text!,
      };
    }
    if (type === "error") {
      return { type: "error", text: value.text! };
    }
    return value;
  }

  function toFormula(value: CellValue): FormulaResult {
    switch (value.type) {
      case "number":
      case "time":
        return { type: "number", number: value.number };
      case "date":
        return {
          type: "number",
          number: formulas!.module!.serial(value.number, formulas!.settings),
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
  function toShown(cell: Element, result: FormulaResult): CellValue | null {
    if (result.type === "number") {
      const code = cell.getAttribute("data-odr-format") || "";
      const category = formulas!.module!.category(code);
      if (category === null) {
        return null;
      }
      const days = formulas!.module!.days(result.number, formulas!.settings);
      const text = formulas!.module!.format(
        category === "date"
          ? formulas!.module!.serial(days, {})
          : result.number,
        code,
        formulas!.locale,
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
        text: formulas!.booleanWords![result.boolean ? 0 : 1],
      };
    }
    if (result.type === "empty") {
      return { type: "empty" };
    }
    return { type: result.type, text: result.text };
  }

  /// Computes the marked formula cells of @p entries. Returns each marked
  /// cell's result, null where the evaluator has none: also in a cycle.
  function compute(entries: MovedReader[], names: FormulaName[]) {
    const byCell = new Map<HTMLTableCellElement, MovedReader>();
    // each other cell of an array formula's range, with its place in it
    const owners = new Map<
      HTMLTableCellElement,
      { entry: MovedReader; column: number; row: number }
    >();
    entries.forEach((entry) => {
      byCell.set(entry.cell, entry);
      positionsOf(entry)
        .slice(1)
        .forEach((at) => {
          const cell = sheetApi.cellAt(at.column, at.row);
          if (cell !== null) {
            owners.set(cell, {
              entry,
              column: at.column - entry.at.column,
              row: at.row - entry.at.row,
            });
          }
        });
    });
    const results = new Map<
      HTMLTableCellElement,
      FormulaResult | FormulaMatrix | null
    >();
    const computing = new Set<HTMLTableCellElement>();
    // the cells a first pass met while they computed
    const circular = new Set<HTMLTableCellElement>();
    let depth = 0;
    let extent: SheetExtent | null = null;

    // `NOW` reads the moment of the edit, in days since 1899-12-30 local time
    const moment = new Date();
    const settings = Object.assign({}, formulas!.settings, {
      now:
        (moment.getTime() - moment.getTimezoneOffset() * 60000) / 86400000 +
        25569,
    });

    function evaluate(
      formula: string | null,
      column: number,
      row: number,
    ): FormulaResult | null {
      if (formula === null) {
        return null;
      }
      return formulas!.module!.evaluate(
        formula,
        formulas!.syntax,
        sheetId,
        column,
        row,
        settings,
        source,
      );
    }

    // `{columns, rows, cells}` for the range an array formula fills
    function evaluateArray(
      formula: string | null,
      column: number,
      row: number,
    ): FormulaMatrix | null {
      if (formula === null) {
        return null;
      }
      return formulas!.module!.evaluateArray(
        formula,
        formulas!.syntax,
        sheetId,
        column,
        row,
        settings,
        source,
      );
    }

    const source: FormulaSource = {
      // a name local to the sheet before one of the whole document
      name(name, at) {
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
      },
      sheet(name) {
        return name.toLowerCase() === formulas!.name ? sheetId : null;
      },
      cell(at, column, row) {
        if (at !== sheetId) {
          return null;
        }
        const cell = sheetApi.cellAt(column, row);
        if (cell === null) {
          // the page shows all of the sheet, or not what lies past the cut
          return cut === null ? { type: "empty" } : null;
        }
        const position = sheetApi.positionOf(cell)!;
        if (position.column !== column || position.row !== row) {
          return { type: "empty" };
        }
        if (iterated.has(cell)) {
          return iterated.get(cell)!;
        }
        const entry = byCell.get(cell);
        let owner = owners.get(cell);
        if (
          owner === undefined &&
          entry !== undefined &&
          entry.array !== null
        ) {
          owner = { entry, column: 0, row: 0 };
        }
        if (owner !== undefined && owner.entry.marked) {
          const array = (
            results.has(owner.entry.cell)
              ? results.get(owner.entry.cell)
              : computeEntry(owner.entry)
          ) as FormulaMatrix | null;
          return array === null ? null : spread(array, owner.column, owner.row);
        }
        if (entry !== undefined && entry.marked) {
          return (
            results.has(cell) ? results.get(cell) : computeEntry(entry)
          ) as FormulaResult | null;
        }
        const shown = shownValue(cell, column, row);
        if (cell.hasAttribute("data-odr-formula") && shown.type === "empty") {
          // a formula without a result, which the file left to a reader
          if (depth >= NESTING) {
            return null;
          }
          ++depth;
          const computed = evaluate(
            entry !== undefined
              ? entry.formula
              : cell.getAttribute("data-odr-formula"),
            column,
            row,
          );
          --depth;
          return computed;
        }
        return toFormula(shown);
      },
      extent() {
        if (cut !== null) {
          return { columns: cut.columns, rows: cut.rows };
        }
        if (extent === null) {
          extent = { columns: 0, rows: 0 };
          table.querySelectorAll("td").forEach((cell) => {
            const at = sheetApi.positionOf(cell);
            if (at !== null) {
              extent!.rows = Math.max(extent!.rows, at.row + 1);
              extent!.columns = Math.max(extent!.columns, at.column + 1);
            }
          });
        }
        return extent;
      },
    };

    // a cell has no result while it computes, so a cycle has no answer
    function computeEntry(
      entry: MovedReader,
    ): FormulaResult | FormulaMatrix | null {
      if (computing.has(entry.cell)) {
        circular.add(entry.cell);
        return null;
      }
      if (depth >= NESTING) {
        return null;
      }
      computing.add(entry.cell);
      ++depth;
      const result =
        entry.array !== null
          ? evaluateArray(entry.formula, entry.at.column, entry.at.row)
          : evaluate(entry.formula, entry.at.column, entry.at.row);
      --depth;
      computing.delete(entry.cell);
      results.set(entry.cell, result);
      return result;
    }

    // the cells of the cycle a step computes, and the value each holds now
    const iterated = new Map<HTMLTableCellElement, FormulaResult>();

    // a cycle the document iterates, as a save does: in reading order, from
    // what the file holds, until no cell changes by the difference. An ods
    // write drops the result of what an edit reaches, so a save starts from 0
    function iterate(group: MovedReader[]) {
      const iteration = formulas!.settings.iteration!;
      group.forEach((entry) => {
        const held: FormulaResult =
          formulas!.syntax === "opendocument"
            ? { type: "empty" }
            : toFormula(
                computed.has(entry.cell)
                  ? computed.get(entry.cell)!
                  : shownValue(entry.cell, entry.at.column, entry.at.row),
              );
        iterated.set(
          entry.cell,
          held.type === "empty" ? { type: "number", number: 0 } : held,
        );
      });
      let converged = false;
      let answered = true;
      for (
        let step = 0;
        step < iteration.steps && !converged && answered;
        ++step
      ) {
        let change = 0;
        for (let i = 0; i < group.length && answered; ++i) {
          const entry = group[i];
          const value =
            entry.array === null
              ? evaluate(entry.formula, entry.at.column, entry.at.row)
              : null;
          if (value === null) {
            answered = false;
          } else {
            change = Math.max(
              change,
              difference(iterated.get(entry.cell)!, value),
            );
            iterated.set(entry.cell, value);
          }
        }
        converged = answered && change < iteration.difference;
      }
      // LibreOffice states `Err:523` past the steps, and Excel keeps the last
      const kept =
        converged || (answered && formulas!.settings.dialect !== "libreoffice");
      group.forEach((entry) => {
        results.set(entry.cell, kept ? iterated.get(entry.cell)! : null);
        iterated.delete(entry.cell);
      });
    }

    const marked = entries.filter((entry) => entry.marked);
    function computeAll() {
      inOrder(marked).forEach((entry) => {
        if (!results.has(entry.cell)) {
          computeEntry(entry);
        }
      });
    }
    computeAll();
    // as a save does: only a group the first pass met a cycle in iterates,
    // since a cell that reads all of its sheet reads itself only as stated
    if (formulas!.settings.iteration && circular.size > 0) {
      const cycles = cyclesOf(marked).filter((group) =>
        group.some((entry) => circular.has(entry.cell)),
      );
      results.clear();
      cycles.forEach(iterate);
      computeAll();
    }
    return results;
  }

  /// The formula cells a result went into, with what they showed before.
  const computed = new Map<HTMLTableCellElement, CellValue>();

  function showResult(
    entry: { cell: HTMLTableCellElement; at: CellPosition },
    value: CellValue,
  ) {
    if (!computed.has(entry.cell)) {
      computed.set(
        entry.cell,
        shownValue(entry.cell, entry.at.column, entry.at.row),
      );
    }
    sheetApi.showValue(entry.at.column, entry.at.row, value);
  }

  /// Puts back what the cells showed, where no result stands in for it now.
  function restoreComputed(kept: Set<HTMLTableCellElement>) {
    computed.forEach((before, cell) => {
      if (kept.has(cell)) {
        return;
      }
      const at = sheetApi.positionOf(cell);
      // an undo may bring a deleted cell back
      if (at !== null) {
        sheetApi.showValue(at.column, at.row, before);
        computed.delete(cell);
      }
    });
  }

  let stale: HTMLTableCellElement[] = [];
  let staleKey = "";

  /// The marks follow the log, not the last write, so an undo takes back what
  /// it made stale and a save clears them with the log. A formula cell
  /// reading a marked one is marked too. Where the page computes, a marked
  /// cell shows its result instead, and only one without an answer is stale.
  function repaintStale() {
    const ops = coalesced();
    const entries = walk(ops);
    let frontier = entries.filter((entry) => entry.marked);
    while (frontier.length > 0) {
      const positions: CellPosition[] = [];
      frontier.forEach((entry) => {
        positions.push(...positionsOf(entry));
      });
      frontier = entries.filter(
        (entry) => !entry.marked && readsAny(entry, positions),
      );
      frontier.forEach((entry) => {
        entry.marked = true;
      });
    }

    for (let j = 0; j < stale.length; ++j) {
      stale[j].classList.remove("odr-sheet-stale");
    }
    stale = [];

    const marked = entries.filter((entry) => entry.marked);
    if (marked.length > 0) {
      loadFormulas();
    }
    // the page opens and computes a formula as the edits moved it
    entries.forEach((entry) => {
      entry.formula = movedFormula(entry);
      if (
        entry.formula !== null &&
        entry.formula !== entry.cell.getAttribute("data-odr-formula")
      ) {
        entry.cell.setAttribute("data-odr-formula", entry.formula);
      }
    });
    // the `paragraph` scope leaves the results to the save
    const computes =
      formulas !== null &&
      formulas.module !== null &&
      odr.editing.scope() !== "paragraph";
    // the results go in after every cell is computed, so none reads another
    // one's new text
    let answers: ReturnType<typeof compute> = new Map();
    if (computes) {
      try {
        answers = compute(entries, namesAfter(ops));
      } catch (e) {
        // a trap can leave the module's memory broken, so it computes no more
        formulas = null;
      }
    }
    const shown = new Set<HTMLTableCellElement>();
    const cells: CellPosition[] = [];
    marked.forEach((entry) => {
      const result = answers.get(entry.cell);
      positionsOf(entry).forEach((at) => {
        const cell = sheetApi.cellAt(at.column, at.row);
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
        const value = element === null ? null : toShown(cell, element);
        if (value !== null) {
          showResult({ cell, at }, value);
          shown.add(cell);
          return;
        }
        cell.classList.add("odr-sheet-stale");
        stale.push(cell);
        cells.push({ column: at.column, row: at.row });
      });
    });
    restoreComputed(shown);

    // A host hears when the set moved, not on every keystroke.
    const key = cells.map((at) => `${at.column}:${at.row}`).join(" ");
    if (key !== staleKey) {
      staleKey = key;
      odr.editing.stale({ sheet, cells });
    }
  }

  // Offsets, not rects: blink scales a rect by the body zoom `viewport_js`
  // applies, and the overlay is laid out under that zoom.
  function place(cell: HTMLElement) {
    // a cell in a far chunk has no geometry until the chunk is laid out
    if (odr.chunks !== undefined) {
      odr.chunks.show(cell);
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
    overlay!.style.left = `${left}px`;
    overlay!.style.top = `${top}px`;
    overlay!.style.width = `${cell.offsetWidth}px`;
    overlay!.style.height = `${cell.offsetHeight}px`;
    overlay!.style.textAlign = style.textAlign;
    overlay!.style.color = style.color;
    overlay!.style.fontFamily = style.fontFamily;
    overlay!.style.fontSize = style.fontSize;
    overlay!.style.fontStyle = style.fontStyle;
    overlay!.style.fontWeight = style.fontWeight;
    grow();
  }

  /// A line typed past the cell's height makes the overlay taller.
  function grow() {
    const cell = sheetApi.cellAt(editingAt!.column, editingAt!.row)!;
    overlay!.style.height = `${cell.offsetHeight}px`;
    overlay!.style.height = `${Math.max(cell.offsetHeight, overlay!.scrollHeight)}px`;
  }

  /// Opens the editor over a cell, holding @p typed or the cell's own string.
  /// The raise is put back down: the overlay shows what it would have.
  function edit(column: number, row: number, typed: string | null) {
    finish();
    if (!odr.editing.isEnabled() || refuseAt(column, row)) {
      return false;
    }
    let cell = sheetApi.cellAt(column, row);
    if (cell === null) {
      // an empty cell of the grid past the content gets its rows and columns
      // made first (`spreadsheet-editing.md` decision 14)
      if (!sheetApi.inGrid(column, row)) {
        return false;
      }
      const made = sheetApi.materialize(column, row);
      if (made === null) {
        refuse("unsupportedEdit", column, row);
        return false;
      }
      created = made;
      cell = sheetApi.cellAt(column, row)!;
    }
    sheetApi.pin({ column, row });
    sheetApi.lower();

    // typed input replaces the formula, so only an opened one needs the module
    const stated =
      typed === null ? cell.getAttribute("data-odr-formula") : null;
    const input =
      stated !== null && formulas !== null && formulas.module !== null
        ? formulas.module.toInput(stated, formulas.syntax, formulas.locale)
        : null;
    if (stated !== null && input === null) {
      refuse("formulaInput", column, row);
      return false;
    }
    const value = sheetApi.valueAt(column, row);
    editingAt = { column, row };
    overlay = document.createElement("textarea");
    overlay.className = "odr-sheet-editor";
    overlay.value =
      typed !== null
        ? typed
        : stated !== null
          ? `=${localized(input!)}`
          : spell(value!);
    opened = typed === null ? overlay.value : null;
    // in the page first, so `place` can measure the lines it holds
    document.body.appendChild(overlay);
    place(cell);
    overlay.addEventListener("keydown", overlayKey);
    overlay.addEventListener("input", grow);
    overlay.addEventListener("blur", finish);
    overlay.focus();
    odr.editing.selectionMoved();
    if (typed === null) {
      overlay.select();
    }
    return true;
  }

  function close() {
    const input = overlay;
    given = null;
    overlay = null;
    editingAt = null;
    odr.editing.selectionMoved();
    if (input !== null) {
      input.remove();
    }
    if (created !== null) {
      sheetApi.unmaterialize(created);
      created = null;
    }
  }

  function untouched() {
    return overlay!.value === opened;
  }

  /// Where @p ops move the position @p at of a cell that is made for the
  /// editor alone. Null where it goes, or where the ops are not known.
  function movedBy(ops: Op[] | null, at: CellPosition): CellPosition | null {
    if (ops === null) {
      return null;
    }
    const to: Record<Axis, number | null> = { column: at.column, row: at.row };
    ops.forEach((op) => {
      const axis = STRUCTURE_OPS[op.op];
      if (axis !== undefined && op.sheet === sheet && to[axis] !== null) {
        to[axis] = movedIndex(op, to[axis]!);
      }
    });
    return to.column === null || to.row === null ? null : (to as CellPosition);
  }

  /// Takes an open editor away while another participant's edit @p moves the
  /// cells, or while its own cell is made for it alone. The function it
  /// answers opens it again where the ops moved it to.
  function suspend(moves: boolean): Resume {
    if (overlay === null || (!moves && created === null)) {
      return function () {};
    }
    const at = editingAt!;
    const cell = created === null ? sheetApi.cellAt(at.column, at.row) : null;
    const typed = untouched() ? null : overlay.value;
    const from = overlay.selectionStart;
    const end = overlay.selectionEnd;
    close();
    return function (ops: Op[] | null) {
      const to = cell === null ? movedBy(ops, at) : sheetApi.positionOf(cell);
      if (
        to !== null &&
        table.isConnected &&
        edit(to.column, to.row, typed) &&
        typed !== null
      ) {
        overlay!.setSelectionRange(from, end);
      }
    };
  }

  /// Ends an open edit: what it holds is committed, and a refused formula is
  /// dropped rather than left in an overlay nothing focuses again.
  function finish() {
    if (!commit(0, 0)) {
      close();
    }
  }

  /// The value the editor holds. Null for a formula the page cannot take,
  /// which @p refused tells of: past the scope, without the evaluator, and
  /// where it does not parse.
  function typedValue(refused: Refuse): WrittenValue | null {
    const text = overlay!.value;
    const at = editingAt!;
    if (text.charAt(0) !== "=") {
      return parse(text);
    }
    if (odr.editing.scope() === "paragraph") {
      refused("outOfScope", at.column, at.row);
      return null;
    }
    if (formulas === null || formulas.module === null) {
      refused("formulaInput", at.column, at.row);
      return null;
    }
    const expression = formulas.module.toFile(
      delocalized(text.slice(1)),
      formulas.syntax,
      formulas.locale,
    );
    if (expression === null) {
      refused("formulaInvalid", at.column, at.row);
      return null;
    }
    return { type: "formula", formula: expression };
  }

  /// The op that would commit the open editor, for a save that does not wait
  /// for it. The page stays as it is, so Escape still drops what is typed.
  function pending(): Op[] {
    given = null;
    // a save tells of nothing, since the text may not be finished
    const value = overlay === null || untouched() ? null : typedValue(() => {});
    if (value === null || holds(editingAt!.column, editingAt!.row, value)) {
      return [];
    }
    given = { text: overlay!.value, value };
    return [
      {
        op: "setCell",
        sheet,
        column: editingAt!.column,
        row: editingAt!.row,
        from: valueBefore(editingAt!.column, editingAt!.row),
        value,
      },
    ];
  }

  /// Writes what a save took from the open editor, which stays open.
  function takeGiven() {
    if (given === null) {
      return;
    }
    const taken = given;
    given = null;
    opened = taken.text;
    if (write(editingAt!.column, editingAt!.row, taken.value, created)) {
      created = null;
    }
  }

  /// Commits what is typed and moves the pin by (@p columns, @p rows). A
  /// refused formula leaves the editor open.
  function commit(columns: number, rows: number) {
    if (overlay === null) {
      return false;
    }
    const at = editingAt!;
    const typed = !untouched();
    const value = typed ? typedValue(refuse) : null;
    if (typed && value === null) {
      return false;
    }
    const made = created;
    created = null;
    close();
    if (!(typed && write(at.column, at.row, value!, made)) && made !== null) {
      sheetApi.unmaterialize(made);
    }
    sheetApi.pin(at);
    if (columns !== 0 || rows !== 0) {
      const next = {
        column: at.column + columns,
        row: rows === 0 ? at.row : sheetApi.rowBeside(at.row, rows),
      };
      if (!sheetApi.goToCell(next.column, next.row)) {
        refuseCut(next.column, next.row);
      }
    }
    return true;
  }

  /// The open editor's own keys, which no config takes away: they are the way
  /// out of the overlay.
  function overlayKey(event: KeyboardEvent) {
    // Typing is the overlay's, not the sheet's underneath it.
    event.stopPropagation();
    // the key is the input method's; WebKit tells by the code alone
    if (event.isComposing || event.keyCode === 229) {
      return;
    }
    if (event.key === "Escape") {
      close();
    } else if (
      event.key === "Enter" &&
      (event.altKey || event.ctrlKey || event.metaKey)
    ) {
      // a line break, as Alt+Enter in Excel and Ctrl+Enter in Calc
      overlay!.setRangeText(
        "\n",
        overlay!.selectionStart,
        overlay!.selectionEnd,
        "end",
      );
      grow();
    } else if (event.key === "Enter") {
      commit(0, event.shiftKey ? -1 : 1);
    } else if (event.key === "Tab") {
      commit(event.shiftKey ? -1 : 1, 0);
    } else {
      return;
    }
    event.preventDefault();
  }

  /// Whether a key at @p target types into a field the page or the host owns.
  function typingIn(target: EventTarget | null) {
    return (
      target !== null &&
      ((target as HTMLElement).isContentEditable ||
        /^(INPUT|TEXTAREA|SELECT)$/.test((target as HTMLElement).tagName))
    );
  }

  /// What a pinned cell does with a key when no editor is open. Captured, so
  /// these never reach the pin and the sort beneath. The chord is `editing.js`'s.
  function pinnedKey(event: KeyboardEvent) {
    if (
      !odr.editing.isEnabled() ||
      overlay !== null ||
      event.ctrlKey ||
      event.metaKey ||
      event.altKey ||
      typingIn(event.target)
    ) {
      return;
    }

    const at = sheetApi.pinned();
    const clears = event.key === "Delete" || event.key === "Backspace";
    if (at === null) {
      return;
    }
    // a pinned header names no one cell
    if (
      (at.column === null || at.row === null) &&
      (!clears || odr.editing.scope() === "paragraph")
    ) {
      return;
    }

    if (event.key === "Enter" || event.key === "F2") {
      edit(at.column!, at.row!, null);
    } else if (clears) {
      if (odr.editing.scope() === "paragraph") {
        if (!refuseAt(at.column!, at.row!)) {
          write(at.column!, at.row!, { type: "empty" });
        }
      } else {
        clearCells();
      }
    } else if (event.key.length === 1) {
      edit(at.column!, at.row!, event.key);
    } else {
      return;
    }
    event.stopPropagation();
    event.preventDefault();
  }

  if (odr.takesKeys("navigation")) {
    document.addEventListener("keydown", pinnedKey, true);
  }

  // `spreadsheet.js` moves the pin; a move past the cut is refused here
  table.addEventListener("odr-sheet-move-refused", (event) => {
    if (odr.editing.isEnabled()) {
      refuseCut(
        (event as CustomEvent<CellPosition>).detail.column,
        (event as CustomEvent<CellPosition>).detail.row,
      );
    }
  });

  window.addEventListener("resize", () => {
    if (overlay !== null) {
      place(sheetApi.cellAt(editingAt!.column, editingAt!.row)!);
    }
  });

  /// The cell under a click: a `td`, or in the grid past the content the
  /// empty cell the grid pinned for that click.
  function targetPosition(event: MouseEvent) {
    let at = sheetApi.positionOf((event.target as Element).closest("td"));
    if (
      at === null &&
      (event.target as Element).closest(
        ".odr-sheet-grid-below,.odr-sheet-grid-right",
      ) !== null
    ) {
      const pin = sheetApi.pinned();
      if (pin !== null && pin.cell === null) {
        at = { column: pin.column!, row: pin.row! };
      }
    }
    return at;
  }

  table.addEventListener("dblclick", (event) => {
    const at = odr.editing.isEnabled() ? targetPosition(event) : null;
    if (at !== null) {
      edit(at.column, at.row, null);
    }
  });

  /// Gesture policy, the viewer's to set. `editOnClick` unstated asks the
  /// pointer. `HtmlConfig::sheet_edit_on_click` states the start value.
  const onClick = document.body.getAttribute("data-odr-sheet-edit-on-click");
  const options: SheetOptions = {
    editOnClick: onClick === null ? null : onClick === "true",
    // the empty grid past the content, which `spreadsheet.js` draws
    grid: sheetApi.hasGrid(),
  };

  /// Whether a click opens the editor, where a double click always does. The
  /// pointer answers only while `editOnClick` is unstated, because it is a
  /// guess: an android WebView reports a fine one on a touch screen.
  function tapEdits() {
    // `!= null` so an unset key a host passes reads as unstated, not as off
    if (options.editOnClick != null) {
      return !!options.editOnClick;
    }
    return (
      typeof window.matchMedia === "function" &&
      window.matchMedia("(pointer: coarse)").matches
    );
  }

  /// Merged into what is set; an unknown key throws.
  function setSheetOptions(value: Partial<SheetOptions> | null) {
    (Object.keys(value || {}) as (keyof SheetOptions)[]).forEach(
      <K extends keyof SheetOptions>(key: K) => {
        if (!Object.prototype.hasOwnProperty.call(options, key)) {
          throw new Error(`odr.editing: unknown sheet option ${key}`);
        }
        options[key] = value![key]!;
      },
    );
    options.grid = sheetApi.setGrid(options.grid);
  }

  function getSheetOptions() {
    const copy = {} as SheetOptions;
    (Object.keys(options) as (keyof SheetOptions)[]).forEach(
      <K extends keyof SheetOptions>(key: K) => {
        copy[key] = options[key];
      },
    );
    // `odr.sheet.setGrid` turns it too
    copy.grid = sheetApi.hasGrid();
    return copy;
  }

  // A locked cell says so on the click, not on the double click. A shift
  // click spans a selection and opens nothing.
  table.addEventListener("click", (event) => {
    const at =
      odr.editing.isEnabled() && overlay === null && !event.shiftKey
        ? targetPosition(event)
        : null;
    if (at === null) {
      return;
    }
    if (lockAt(at.column, at.row) !== null) {
      refuseAt(at.column, at.row);
      return;
    }
    if (tapEdits()) {
      edit(at.column, at.row, null);
    }
  });

  /// The lock on the cell at (@p column, @p row), or null where it has none.
  function lockAt(column: number, row: number): EditRefusedReason | null {
    const cell = sheetApi.cellAt(column, row);
    if (cell === null) {
      return null;
    }
    const lock = cell.getAttribute("data-odr-lock") as EditRefusedReason | null;
    // as `cell_lock` writes it for a page without the module
    if (
      lock === null &&
      formulas === null &&
      cell.hasAttribute("data-odr-formula")
    ) {
      return "formula";
    }
    return lock;
  }

  /// Whether the cell at (@p column, @p row) refuses a write, which is also
  /// what tells the host.
  function refuseAt(column: number, row: number) {
    if (!odr.editing.isEditable()) {
      refuse("readOnly", column, row);
      return true;
    }
    const lock = lockAt(column, row);
    if (lock !== null) {
      refuse(lock, column, row);
      return true;
    }
    return false;
  }

  /// Opens the editor over a cell, as a double click does.
  function editAt(column: number, row: number) {
    return edit(column, row, null);
  }

  /// What the selected cells agree on: a key per property with one value
  /// across them, and none where they differ.
  function summary() {
    const result: Partial<CellStyle> = {};
    const cells = sheetApi.selectedCells();
    if (cells.length === 0) {
      return result;
    }
    const styles = cells.map((at) => styleOf(at.cell));
    KEYS.forEach(<K extends keyof CellStyle>(key: K) => {
      for (let i = 1; i < styles.length; ++i) {
        if (styles[i][key] !== styles[0][key]) {
          return;
        }
      }
      result[key] = styles[0][key];
    });
    return result;
  }

  let lastReported: string | null = null;

  function reportSelection(force: boolean) {
    if (!odr.editing.isEnabled()) {
      return;
    }
    const shown = summary();
    const key = JSON.stringify(shown);
    if (key === lastReported && force !== true) {
      return;
    }
    lastReported = key;
    odr.editing.selectionChanged(shown);
  }

  table.addEventListener("odr-sheet-select", () => {
    reportSelection(false);
    odr.editing.selectionMoved();
  });

  /// The pin and the focus as `collaborative-editing.md` presence item 2
  /// addresses them; a header's row or column spans what the page renders.
  /// Null where nothing is pinned.
  function presence(): CellSelection | null {
    const range = sheetApi.selection();
    if (range === null) {
      return null;
    }
    const pin = sheetApi.pinned();
    // the first and the last row shown may be neighbours under a sort
    const rows =
      range.focus === null ? sheetApi.selectedRows().sort((a, b) => a - b) : [];
    const anchor =
      range.focus === null
        ? { column: range.columns[0], row: rows[0] }
        : { column: pin!.column!, row: pin!.row! };
    const focus =
      range.focus === null
        ? { column: range.columns[1], row: rows[rows.length - 1] }
        : range.focus;
    return {
      sheet,
      ranges: [{ anchor, focus }],
      editing: editingAt !== null,
    };
  }

  /// Where @p selection shows: its focus cell outlined, dashed until its
  /// owner has the editor open, and a range wider than that cell tinted.
  function resolveSelection(selection: CellSelection): ShownSelection {
    const boxes: OutlineBox[] = [];
    selection.ranges.forEach((range) => {
      const focus = range.focus;
      boxes.push({
        rect() {
          return sheetApi.rectOf(
            [focus.column, focus.column],
            [focus.row, focus.row],
          );
        },
        dashed: !selection.editing,
      });
      const columns = [range.anchor.column, focus.column].sort(
        (a, b) => a - b,
      ) as [number, number];
      const rows = [range.anchor.row, focus.row].sort((a, b) => a - b) as [
        number,
        number,
      ];
      if (columns[0] !== columns[1] || rows[0] !== rows[1]) {
        boxes.push({
          rect() {
            return sheetApi.rectOf(columns, rows);
          },
          fill: true,
        });
      }
    });
    const last = selection.ranges[selection.ranges.length - 1];
    const target =
      last === undefined
        ? null
        : sheetApi.cellAt(last.focus.column, last.focus.row);
    // a row in a chunk the page has not filled yet; it fills them downwards
    const unfilled =
      last !== undefined &&
      target === null &&
      sheetApi.rectOf(
        [last.focus.column, last.focus.column],
        [last.focus.row, last.focus.row],
      ) === null;
    return {
      ranges: [],
      caret: null,
      boxes,
      target: target || table,
      away:
        unfilled && table.getBoundingClientRect().height > 0
          ? "bottom"
          : undefined,
    };
  }

  /// A style op on a cell, or on a row or a column where @p column or @p row
  /// is null. @p shown is the style the cell, or the first cell of the row or
  /// column, had before; the op's `from` takes @p style's keys from it.
  function styleOp(
    kind: "setCellStyle" | "setRowStyle" | "setColumnStyle",
    column: number | null,
    row: number | null,
    style: FormatStyle,
    shown: CellStyle,
  ) {
    const op: Op = { op: kind, sheet };
    if (column !== null) {
      op.column = column;
    }
    if (row !== null) {
      op.row = row;
    }
    op.from = {};
    Object.keys(style).forEach((key) => {
      op.from[key] = shown[key as keyof CellStyle];
    });
    // the wire has no unsized cell
    if (op.from.size === null) {
      op.from.size = "11pt";
    }
    op.style = Object.assign({}, style);
    return op;
  }

  /// Formats the selection; on an empty cell of the grid past the content,
  /// its rows and columns are made first, and the step owns them as an
  /// edit's does (`spreadsheet-editing.md` decision 14). A style
  /// `formatCells` refuses takes them away again.
  function format(style: FormatStyle) {
    const pin = sheetApi.pinned();
    let made = null;
    if (
      pin !== null &&
      pin.cell === null &&
      pin.column !== null &&
      pin.row !== null &&
      odr.editing.isEnabled() &&
      odr.editing.isEditable()
    ) {
      made = sheetApi.materialize(pin.column, pin.row);
      if (made === null) {
        refuse("unsupportedEdit", pin.column, pin.row);
        return false;
      }
      sheetApi.pin({ column: pin.column, row: pin.row });
    }
    const steps = shared.history.length;
    const done = formatCells(style);
    if (made !== null) {
      if (done && shared.history.length > steps) {
        const entry = shared.history[shared.history.length - 1];
        const undo = entry.undo;
        const redo = entry.redo;
        entry.undo = function () {
          undo();
          sheetApi.unmaterialize(made);
        };
        entry.redo = function () {
          sheetApi.rematerialize(made);
          redo();
        };
      } else {
        sheetApi.unmaterialize(made);
      }
    }
    return done;
  }

  /// States @p style on every selected cell as one undo step. A lock refuses
  /// a value, not a style.
  function formatCells(style: FormatStyle) {
    finish();
    if (!odr.editing.isEnabled()) {
      return false;
    }
    if (!odr.editing.isEditable()) {
      odr.editing.refuse("readOnly", { sheet });
      return false;
    }
    if (!styles) {
      odr.editing.refuse("unsupportedEdit", { sheet });
      return false;
    }
    const cells = sheetApi.selectedCells();
    if (
      cells.length === 0 ||
      Object.keys(style).length === 0 ||
      !valid(style)
    ) {
      odr.editing.refuse("unsupportedEdit", { sheet });
      return false;
    }
    const ops: Op[] = [];
    const interned = style.color === undefined ? null : internedColors();
    const before = function (cell: HTMLElement) {
      const shown = styleOf(cell);
      if (interned !== null) {
        shown.color = statedColor(cell, interned);
      }
      return shown;
    };
    // a header stands for its whole row or column, past the rendered extent
    const pin = sheetApi.pinned()!;
    const header = pin.row === null || pin.column === null;
    if (header) {
      const op = styleOp(
        pin.row === null ? "setColumnStyle" : "setRowStyle",
        pin.column,
        pin.row,
        style,
        before(cells[0].cell),
      );
      // `from` is one style for all of the cells
      const uniform = cells.every((at) => {
        const held = before(at.cell);
        return Object.keys(op.from).every(
          (key) => held[key as keyof CellStyle] === op.from[key],
        );
      });
      ops.push(noted(op, uniform));
    } else {
      cells.forEach((at) => {
        ops.push(
          styleOp("setCellStyle", at.column, at.row, style, before(at.cell)),
        );
      });
    }
    paintCells(cells, style, ops);
    reportSelection(true);
    return true;
  }

  /// Paints @p style on @p cells as one step of @p ops.
  function paintCells(cells: SelectedCell[], style: FormatStyle, ops: Op[]) {
    const befores: StyledNode[][] = [];
    const afters: StyledNode[][] = [];
    const rows = new Set<number>();
    cells.forEach((at) => {
      befores.push(snapshot(at.cell));
      paintCell(at.cell, style);
      afters.push(snapshot(at.cell));
      rows.add(at.row);
    });
    const reflow = function () {
      sheetApi.reflowRows(Array.from(rows));
    };
    shared.record({
      sheet,
      table,
      replay,
      ops,
      undo() {
        befores.forEach(restore);
        reflow();
      },
      redo() {
        afters.forEach(restore);
        reflow();
      },
    });
    reflow();
    odr.editing.changed();
  }

  /// A mixed selection turns on, as Word does.
  function toggle(property: ToggleProperty) {
    if (TOGGLES.indexOf(property) === -1) {
      odr.editing.refuse("unsupportedEdit", { sheet });
      return false;
    }
    const style: FormatStyle = {};
    style[property as SheetToggle] =
      summary()[property as SheetToggle] !== true;
    return format(style);
  }

  /// Whether @p count rows or columns at @p index cut through the range of an
  /// array formula, which the library refuses as it refuses a cut merge.
  function cutsArray(
    axis: Axis,
    index: number,
    count: number,
    insert: boolean,
  ) {
    return walk(coalesced()).some((entry) => {
      if (entry.array === null) {
        return false;
      }
      const first = entry.at[axis];
      const last =
        first + (axis === "row" ? entry.array.rows : entry.array.columns) - 1;
      if (insert) {
        return first < index && index <= last;
      }
      const end = index + count - 1;
      return !(end < first || index > last || (index <= first && end >= last));
    });
  }

  /// Edits the selected rows or columns as one undo step; @p after inserts
  /// after the selection. Captures formulas before the first structural edit.
  function editStructure(axis: Axis, insert: boolean, after: boolean) {
    finish();
    if (!odr.editing.isEnabled()) {
      return false;
    }
    if (!odr.editing.isEditable()) {
      odr.editing.refuse("readOnly", { sheet });
      return false;
    }
    readersOf();
    const range = sheetApi.selection();
    const span =
      range === null ? null : axis === "row" ? range.rows : range.columns;
    const index = span === null ? null : after ? span[1] + 1 : span[0];
    const rows = axis === "row" ? sheetApi.selectedRows() : [];
    const count =
      span === null
        ? 0
        : axis === "row"
          ? rows.length
          : insert
            ? span[1] - span[0] + 1
            : Math.min(span[1] + 1, sheetApi.extent().columns) - span[0];
    // the grid past the content is empty: nothing moves, nothing to record
    if (
      index !== null &&
      (axis === "row" ? sheetApi.inGrid(0, index) : sheetApi.inGrid(index, 0))
    ) {
      return true;
    }
    const runs =
      insert || axis === "column" || index === null
        ? [{ index, count }]
        : runsOf(rows.filter((row) => !sheetApi.inGrid(0, row)));
    const cuts = runs.some(
      (run) =>
        run.index !== null && cutsArray(axis, run.index, run.count, insert),
    );
    if (
      count < 1 ||
      cuts ||
      !moveLines(axis, insert, runs as RowRun[], after)
    ) {
      const detail: Refusal = { sheet };
      detail[axis] = index;
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    reportSelection(true);
    return true;
  }

  /// Inserts or deletes the rows or columns of @p runs as one step.
  function moveLines(
    axis: Axis,
    insert: boolean,
    runs: RowRun[],
    after?: boolean,
  ) {
    shared.captureFormulas();
    const index = runs[0].index;
    const count = runs[0].count;
    let taken: ColumnSlice | TakenRows[] | HTMLTableRowElement[] | null;
    if (axis === "column") {
      taken = insert
        ? sheetApi.insertColumns(index, count)
        : sheetApi.deleteColumns(index, count);
    } else if (insert) {
      taken = sheetApi.insertRows(index, count, after);
      taken = taken === null ? null : [{ index, rows: taken }];
    } else {
      taken = sheetApi.deleteRuns(runs);
    }
    if (taken === null) {
      return false;
    }
    const takeOut = function () {
      if (axis === "column") {
        sheetApi.deleteColumns(index, count);
      } else {
        sheetApi.deleteRuns(runs);
      }
    };
    const putBack = function () {
      if (axis === "column") {
        sheetApi.restoreColumns(index, taken as ColumnSlice);
      } else {
        sheetApi.restoreRuns(taken as TakenRows[], after);
      }
    };
    recordOps(
      runs.map((run) => {
        const op: Op = {
          op:
            (insert ? "insert" : "delete") +
            (axis === "row" ? "Rows" : "Columns"),
          sheet,
        };
        op[axis] = run.index;
        op.count = run.count;
        return op;
      }),
      insert ? takeOut : putBack,
      insert ? putBack : takeOut,
    );
    return true;
  }

  /// The cells @p op names: one, or each of a row or column the page shows.
  /// A cell of the grid past the content is made, and the step owns it.
  function cellsOf(op: Op): SelectedCell[] {
    if (op.op === "setCellStyle") {
      const cell = sheetApi.cellAt(op.column, op.row);
      return cell === null ? [] : [{ cell, column: op.column, row: op.row }];
    }
    const extent = sheetApi.extent();
    const result: SelectedCell[] = [];
    const seen = new Set<HTMLTableCellElement>();
    const length = op.op === "setRowStyle" ? extent.columns : extent.rows;
    for (let i = 0; i < length; ++i) {
      const column = op.op === "setRowStyle" ? i : op.column;
      const row = op.op === "setRowStyle" ? op.row : i;
      const at = sheetApi.cellAt(column, row);
      if (at !== null && !seen.has(at)) {
        seen.add(at);
        result.push({ cell: at, column, row });
      }
    }
    return result;
  }

  /// Applies another participant's @p op to this sheet; false where it cannot.
  function applyOp(op: Op) {
    const axis = STRUCTURE_OPS[op.op];
    if (axis !== undefined) {
      readersOf();
      // the grid past the content is empty: nothing moves
      const index = op[axis];
      if (
        axis === "row" ? sheetApi.inGrid(0, index) : sheetApi.inGrid(index, 0)
      ) {
        return true;
      }
      return moveLines(axis, op.op.indexOf("insert") === 0, [
        { index, count: op.count },
      ]);
    }
    if (op.op === "setCell") {
      if (
        op.value.type === "formula" &&
        (formulas === null || formulas.module === null)
      ) {
        return false;
      }
    } else if (STYLE_OPS.indexOf(op.op) === -1 || !styles || !valid(op.style)) {
      return false;
    }
    let made = null;
    if (
      (op.op === "setCell" || op.op === "setCellStyle") &&
      sheetApi.cellAt(op.column, op.row) === null
    ) {
      made = sheetApi.materialize(op.column, op.row);
      if (made === null) {
        return false;
      }
    }
    if (op.op === "setCell") {
      if (write(op.column, op.row, op.value, made)) {
        return true;
      }
      // nothing written is right only where the cell holds the value already
      const held =
        sheetApi.cellAt(op.column, op.row) !== null &&
        holds(op.column, op.row, op.value);
      if (made !== null) {
        sheetApi.unmaterialize(made);
      }
      return held;
    }
    paintCells(cellsOf(op), op.style, [op]);
    if (made !== null) {
      const entry = shared.history[shared.history.length - 1];
      const undo = entry.undo;
      entry.undo = function () {
        undo();
        sheetApi.unmaterialize(made);
      };
    }
    return true;
  }

  /// Inserts as many rows as the selection spans, `above` it or `below` it.
  function insertRows(where?: "above" | "below") {
    if (where !== undefined && where !== "above" && where !== "below") {
      odr.editing.refuse("unsupportedEdit", { sheet });
      return false;
    }
    return editStructure("row", true, where === "below");
  }

  /// Inserts as many columns as the selection spans, `left` of it or `right`
  /// of it.
  function insertColumns(where?: "left" | "right") {
    if (where !== undefined && where !== "left" && where !== "right") {
      odr.editing.refuse("unsupportedEdit", { sheet });
      return false;
    }
    return editStructure("column", true, where === "right");
  }

  const chords: Record<string, SheetToggle | undefined> = {
    b: "bold",
    i: "italic",
    u: "underline",
  };

  /// The formatting chords, where the config gives the scripts the shortcuts.
  function chordKey(event: KeyboardEvent) {
    if (
      !odr.editing.isEnabled() ||
      overlay !== null ||
      event.altKey ||
      !(event.ctrlKey || event.metaKey) ||
      typingIn(event.target)
    ) {
      return;
    }
    // a header selected: Shift with `+` inserts before it, `-` deletes, as in
    // Excel
    const pin = sheetApi.pinned();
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
      editStructure(axis, true, false);
    } else if (axis !== null && event.key === "-" && !event.shiftKey) {
      editStructure(axis, false, false);
    } else {
      const property = chords[event.key.toLowerCase()];
      // an empty cell of the grid has no `td` yet, and `format` makes one
      const empty = pin !== null && pin.cell === null && pin.row !== null;
      if (
        property === undefined ||
        (sheetApi.selectedCells().length === 0 && !empty)
      ) {
        return;
      }
      toggle(property);
    }
    event.stopPropagation();
    event.preventDefault();
  }

  if (odr.takesKeys("shortcuts")) {
    document.addEventListener("keydown", chordKey, true);
  }

  return {
    sheet: sheetApi,
    index() {
      return sheet;
    },
    place(index) {
      sheet = index;
    },
    finish,
    pending,
    takeGiven,
    suspend,
    apply: applyOp,
    presence,
    resolveSelection,
    close,
    coalesced,
    captureFormulas: readersOf,
    loadFormulas,
    setOptions: setSheetOptions,
    getOptions: getSheetOptions,
    lockAt,
    refuseAt,
    editAt,
    format,
    toggle,
    insertRows,
    deleteRows() {
      return editStructure("row", false, false);
    },
    insertColumns,
    deleteColumns() {
      return editStructure("column", false, false);
    },
    enable() {
      loadFormulas();
      reportSelection(true);
      if (cut !== null) {
        odr.editing.refuse("sheetCut", {
          sheet,
          columns: cut.columns,
          rows: cut.rows,
        });
      }
    },
    committed() {
      // what the formula cells and the names read, where the saved rows put it
      readers = walk(coalesced());
      if (formulas !== null) {
        formulas.savedMoves = formulas.savedMoves.concat(
          coalesced().filter((op) => STRUCTURE_OPS[op.op] !== undefined),
        );
      }
      // the results shown are the ones the save wrote
      computed.clear();
    },
    repaint: repaintStale,
  };
}
