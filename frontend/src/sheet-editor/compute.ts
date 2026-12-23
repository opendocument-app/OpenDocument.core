// Computing the formula cells an edit reaches: the order to compute in, and
// the cycles a document iterates. It knows no page: what a formula reads is
// the evaluator's.

import type { FormulaMatrix, FormulaResult } from "../odr.ts";
import { positionsOf, readsAny } from "./ranges.ts";
import type { CellBox, FormulaPlace } from "./ranges.ts";

/// A formula cell and what it reads; `marked` where it is to be computed.
export interface FormulaEntry extends FormulaPlace {
  reads: CellBox[];
  marked: boolean;
}

/// Computes one entry from what the cells hold, null where it has no answer.
export interface Evaluator<Entry> {
  evaluate(entry: Entry): FormulaResult | null;
  /// `{columns, rows, cells}` for the range an array formula fills
  evaluateArray(entry: Entry): FormulaMatrix | null;
  /// What the cell of a cycle holds ahead of the first step.
  held(entry: Entry): FormulaResult;
}

/// How a document iterates a cycle.
export interface Iteration {
  steps: number;
  difference: number;
  /// Whether a cycle that does not settle keeps the last step.
  keepsLast: boolean;
}

/// The deepest a formula cell the page has no result for computes inside
/// another. Each level nests an evaluation in the wasm stack.
export const NESTING = 16;

/// For each of the @p marked entries, the ones it reads, itself too.
function readsOf(marked: FormulaEntry[]) {
  const byPosition = new Map<string, number>();
  marked.forEach((entry, i) => {
    positionsOf(entry).forEach((at) => {
      byPosition.set(`${at.column},${at.row}`, i);
    });
  });
  return marked.map((entry) => {
    const seen = new Set<number>();
    entry.reads.forEach((box) => {
      const area = (box[1] - box[0] + 1) * (box[3] - box[2] + 1);
      if (area <= marked.length) {
        for (let row = box[2]; row <= box[3]; ++row) {
          for (let column = box[0]; column <= box[1]; ++column) {
            const j = byPosition.get(`${column},${row}`);
            if (j !== undefined) {
              seen.add(j);
            }
          }
        }
        return;
      }
      marked.forEach((other, j) => {
        if (readsAny({ reads: [box] }, positionsOf(other))) {
          seen.add(j);
        }
      });
    });
    return seen;
  });
}

/// The @p marked entries, each after the marked ones it reads, so no
/// evaluation nests in another. The ones this cannot order come last: a
/// cycle, and a read of all of the sheet that looks like one.
export function inOrder<Entry extends FormulaEntry>(marked: Entry[]) {
  const dependents = marked.map((): number[] => []);
  const waits = marked.map(() => 0);
  readsOf(marked).forEach((seen, i) => {
    // a cell has no result while it computes, so reading itself gives
    // no answer, and a read of all its sheet still computes
    seen.forEach((j) => {
      if (j !== i) {
        dependents[j].push(i);
        ++waits[i];
      }
    });
  });
  const result: Entry[] = [];
  const ready: number[] = [];
  waits.forEach((count, i) => {
    if (count === 0) {
      ready.push(i);
    }
  });
  while (ready.length > 0) {
    const next = ready.pop()!;
    result.push(marked[next]);
    dependents[next].forEach((i) => {
      if (--waits[i] === 0) {
        ready.push(i);
      }
    });
  }
  marked.forEach((entry, i) => {
    if (waits[i] > 0) {
      result.push(entry);
    }
  });
  return result;
}

/// The groups of the @p marked entries that read each other, each after
/// the groups it reads (Kosaraju), as a recalculation iterates them.
export function cyclesOf<Entry extends FormulaEntry>(marked: Entry[]) {
  const reads = readsOf(marked);
  const readers = marked.map((): number[] => []);
  reads.forEach((seen, i) => {
    seen.forEach((j) => {
      readers[j].push(i);
    });
  });
  const finished: number[] = [];
  const seen = marked.map(() => false);
  marked.forEach((entry, start) => {
    if (seen[start]) {
      return;
    }
    seen[start] = true;
    const stack: [entry: number, rest: number[]][] = [
      [start, Array.from(reads[start])],
    ];
    while (stack.length > 0) {
      const top = stack[stack.length - 1];
      if (top[1].length > 0) {
        const j = top[1].pop()!;
        if (!seen[j]) {
          seen[j] = true;
          stack.push([j, Array.from(reads[j])]);
        }
      } else {
        finished.push(top[0]);
        stack.pop();
      }
    }
  });
  // over who reads each, latest finished first, gives the groups that
  // nothing reads first, so the list turns over at the end
  const placed = marked.map(() => false);
  const result: Entry[][] = [];
  finished.reverse().forEach((start) => {
    if (placed[start]) {
      return;
    }
    placed[start] = true;
    const group: number[] = [];
    const pending = [start];
    while (pending.length > 0) {
      const i = pending.pop()!;
      group.push(i);
      readers[i].forEach((j) => {
        if (!placed[j]) {
          placed[j] = true;
          pending.push(j);
        }
      });
    }
    if (group.length > 1 || reads[start].has(start)) {
      group.sort((a, b) => {
        const one = marked[a].at;
        const other = marked[b].at;
        return one.row - other.row || one.column - other.column;
      });
      result.push(group.map((i) => marked[i]));
    }
  });
  return result.reverse();
}

/// How far apart two steps of a cycle leave a cell: infinite where they
/// change what it is.
export function difference(before: FormulaResult, after: FormulaResult) {
  if (before.type === "number" && after.type === "number") {
    return Math.abs(after.number - before.number);
  }
  return JSON.stringify(before) === JSON.stringify(after) ? 0 : Infinity;
}

/// Computes the marked ones of some entries, once. Reading a cell during it
/// goes through `iterating` and `resultOf`.
export class Computation<Entry extends FormulaEntry> {
  /// Each marked entry's result, null where the evaluator has none: also in a
  /// cycle.
  readonly results = new Map<Entry, FormulaResult | FormulaMatrix | null>();
  private readonly marked: Entry[];
  private readonly evaluator: Evaluator<Entry>;
  private readonly iteration: Iteration | null;
  private readonly computing = new Set<Entry>();
  /// the cells a first pass met while they computed
  private readonly circular = new Set<Entry>();
  /// the cells of the cycle a step computes, and the value each holds now
  private readonly iterated = new Map<Entry, FormulaResult>();
  private depth = 0;

  constructor(
    entries: Entry[],
    evaluator: Evaluator<Entry>,
    iteration: Iteration | null,
  ) {
    this.marked = entries.filter((entry) => entry.marked);
    this.evaluator = evaluator;
    this.iteration = iteration;
  }

  run() {
    this.computeAll();
    // as a save does: only a group the first pass met a cycle in iterates,
    // since a cell that reads all of its sheet reads itself only as stated
    const iteration = this.iteration;
    if (iteration !== null && this.circular.size > 0) {
      const cycles = cyclesOf(this.marked).filter((group) =>
        group.some((entry) => this.circular.has(entry)),
      );
      this.results.clear();
      cycles.forEach((group) => {
        this.iterate(group, iteration);
      });
      this.computeAll();
    }
  }

  /// What @p entry holds in the step of its cycle, undefined for one that is
  /// in none now.
  iterating(entry: Entry) {
    return this.iterated.get(entry);
  }

  /// The result of the marked @p entry, computed now where it has none yet.
  resultOf(entry: Entry) {
    return this.results.has(entry)
      ? this.results.get(entry)!
      : this.compute(entry);
  }

  /// Runs an evaluation inside another, null where that is too deep.
  nested<Result>(evaluate: () => Result): Result | null {
    if (this.depth >= NESTING) {
      return null;
    }
    ++this.depth;
    const result = evaluate();
    --this.depth;
    return result;
  }

  private computeAll() {
    inOrder(this.marked).forEach((entry) => {
      if (!this.results.has(entry)) {
        this.compute(entry);
      }
    });
  }

  // a cell has no result while it computes, so a cycle has no answer
  private compute(entry: Entry): FormulaResult | FormulaMatrix | null {
    if (this.computing.has(entry)) {
      this.circular.add(entry);
      return null;
    }
    if (this.depth >= NESTING) {
      return null;
    }
    this.computing.add(entry);
    const result = this.nested(() =>
      entry.array !== null
        ? this.evaluator.evaluateArray(entry)
        : this.evaluator.evaluate(entry),
    );
    this.computing.delete(entry);
    this.results.set(entry, result);
    return result;
  }

  // a cycle the document iterates, as a save does: in reading order, from
  // what the file holds, until no cell changes by the difference
  private iterate(group: Entry[], iteration: Iteration) {
    group.forEach((entry) => {
      const held = this.evaluator.held(entry);
      this.iterated.set(
        entry,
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
          entry.array === null ? this.evaluator.evaluate(entry) : null;
        if (value === null) {
          answered = false;
        } else {
          change = Math.max(
            change,
            difference(this.iterated.get(entry)!, value),
          );
          this.iterated.set(entry, value);
        }
      }
      converged = answered && change < iteration.difference;
    }
    const kept = converged || (answered && iteration.keepsLast);
    group.forEach((entry) => {
      this.results.set(entry, kept ? this.iterated.get(entry)! : null);
      this.iterated.delete(entry);
    });
  }
}
