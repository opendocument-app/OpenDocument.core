import assert from "node:assert/strict";
import { test } from "node:test";

import type { FormulaResult } from "../src/odr.ts";
import {
  Computation,
  NESTING,
  cyclesOf,
  difference,
  inOrder,
} from "../src/sheet-editor/compute.ts";
import type { FormulaEntry, Iteration } from "../src/sheet-editor/compute.ts";
import type { CellBox } from "../src/sheet-editor/ranges.ts";

/// A formula in column A that reads @p rows of it.
function entry(row: number, ...rows: number[]): FormulaEntry {
  return {
    at: { column: 0, row },
    array: null,
    reads: rows.map((at): CellBox => [0, 0, at, at]),
    marked: true,
  };
}

function rowsOf(entries: FormulaEntry[]) {
  return entries.map((one) => one.at.row);
}

/// Computes every entry as @p step of the sum of what it reads; an entry
/// `stated` to read nothing still reads the rows @p hidden names for it.
function compute(
  entries: FormulaEntry[],
  step: (sum: number) => number,
  iteration: Iteration | null = null,
  hidden: Map<FormulaEntry, FormulaEntry[]> = new Map(),
) {
  const byRow = new Map(entries.map((one) => [one.at.row, one]));
  const computation: Computation<FormulaEntry> = new Computation(
    entries,
    {
      evaluate(one): FormulaResult | null {
        let sum = 0;
        const reads = one.reads
          .map((box) => byRow.get(box[2])!)
          .concat(hidden.get(one) ?? []);
        for (const other of reads) {
          const value =
            computation.iterating(other) ?? computation.resultOf(other);
          if (value === null || !("type" in value)) {
            return null;
          }
          sum += value.type === "number" ? value.number : 0;
        }
        return { type: "number", number: step(sum) };
      },
      evaluateArray: () => null,
      held: () => ({ type: "empty" }),
    },
    iteration,
  );
  computation.run();
  return entries.map((one) => {
    const result = computation.results.get(one);
    return result && "type" in result && result.type === "number"
      ? result.number
      : null;
  });
}

test("an entry comes after the ones it reads, a cycle last", () => {
  const entries = [
    entry(0, 1),
    entry(1, 2),
    entry(2),
    entry(3, 4),
    entry(4, 3),
  ];
  assert.deepEqual(rowsOf(inOrder(entries)), [2, 1, 0, 3, 4]);
});

test("a wide range orders as its single cells do", () => {
  const sum = entry(0);
  sum.reads = [[0, 5, 1, Infinity]];
  assert.deepEqual(rowsOf(inOrder([sum, entry(1), entry(2)])).at(-1), 0);
});

test("an array formula is read at every cell it fills", () => {
  const array = entry(5);
  array.array = { columns: 1, rows: 3 };
  assert.deepEqual(rowsOf(inOrder([entry(0, 7), array])), [5, 0]);
});

test("cycles come after the ones they read, in reading order", () => {
  const entries = [entry(0, 1, 3), entry(1, 0), entry(3, 4), entry(4, 3)];
  assert.deepEqual(cyclesOf(entries).map(rowsOf), [
    [3, 4],
    [0, 1],
  ]);
  assert.deepEqual(cyclesOf([entry(0, 0), entry(1, 0)]).map(rowsOf), [[0]]);
});

test("a long chain computes without nesting", () => {
  const entries = Array.from({ length: 200 }, (_, row) =>
    row === 199 ? entry(row) : entry(row, row + 1),
  );
  assert.equal(compute(entries, (sum) => sum + 1)[0], 200);
});

test("a read nothing states nests only so deep", () => {
  const entries = Array.from({ length: NESTING + 1 }, (_, row) => entry(row));
  // the first to compute is the last of them
  const hidden = new Map(
    entries.map((one, row) => [one, row > 0 ? [entries[row - 1]] : []]),
  );
  const results = compute(entries, (sum) => sum + 1, null, hidden);
  assert.equal(results[0], 1);
  assert.equal(results[NESTING], null);
});

test("a cycle has no answer where the document does not iterate", () => {
  const entries = [entry(0, 1), entry(1, 0), entry(2)];
  assert.deepEqual(
    compute(entries, (sum) => sum + 1),
    [null, null, 1],
  );
});

test("a cycle iterates until it settles, and its reader follows", () => {
  const iteration = { steps: 100, difference: 1e-9, keepsLast: false };
  const [x, reader] = compute(
    [entry(0, 0), entry(1, 0)],
    (sum) => sum / 2 + 1,
    iteration,
  );
  assert.ok(Math.abs(x! - 2) < 1e-6);
  assert.ok(Math.abs(reader! - 2) < 1e-6);
});

test("past its steps a cycle keeps the last one, or nothing", () => {
  const iteration = { steps: 5, difference: 0.1, keepsLast: true };
  const next = (sum: number) => sum + 1;
  assert.deepEqual(compute([entry(0, 0)], next, iteration), [5]);
  assert.deepEqual(
    compute([entry(0, 0)], next, { ...iteration, keepsLast: false }),
    [null],
  );
});

test("two results are as far apart as their numbers, else infinitely", () => {
  assert.equal(
    difference({ type: "number", number: 1 }, { type: "number", number: 3 }),
    2,
  );
  assert.equal(
    difference({ type: "string", text: "a" }, { type: "string", text: "a" }),
    0,
  );
  assert.equal(
    difference({ type: "string", text: "a" }, { type: "number", number: 1 }),
    Infinity,
  );
});
