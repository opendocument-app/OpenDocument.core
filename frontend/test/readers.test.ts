import assert from "node:assert/strict";
import { test } from "node:test";

import type { Op } from "../src/odr.ts";
import type { CellBox } from "../src/sheet-editor/ranges.ts";
import {
  boxesOf,
  markDependents,
  movedReaders,
} from "../src/sheet-editor/readers.ts";
import type { Reader, WrittenFormula } from "../src/sheet-editor/readers.ts";

/// A formula in column B that reads @p reads.
function reader(cell: string, row: number, ...reads: CellBox[]) {
  const result: Reader<string> = {
    cell,
    formula: cell,
    moves: [],
    array: null,
    at: { column: 1, row },
    reads,
  };
  return result;
}

const none = new WeakMap<Op, WrittenFormula<string>>();

test("the stated reads are the ones on the sheet itself", () => {
  assert.deepEqual(boxesOf("0,1,2,3,4 1,0,0,0,0 0,0,0,0,*", 0), [
    [1, 2, 3, 4],
    [0, 0, 0, Infinity],
  ]);
  assert.deepEqual(boxesOf("", 0), []);
});

test("a write marks its readers, and theirs", () => {
  const readers = [
    reader("sum", 0, [0, 0, 0, 3]),
    reader("of sum", 1, [1, 1, 0, 0]),
    reader("other", 2, [0, 0, 9, 9]),
  ];
  const entries = movedReaders(
    readers,
    [{ op: "setCell", column: 0, row: 2 }],
    none,
    0,
  );
  assert.deepEqual(
    entries.map((entry) => entry.marked),
    [true, false, false],
  );
  markDependents(entries);
  assert.deepEqual(
    entries.map((entry) => entry.marked),
    [true, true, false],
  );
});

test("a write takes the formula of its cell, and brings its own", () => {
  const op: Op = {
    op: "setCell",
    column: 1,
    row: 0,
    value: { type: "formula", formula: "A5" },
  };
  const written = new WeakMap([[op, { cell: "old", reads: "0,0,0,4,4" }]]);
  const readers = [reader("old", 0, [0, 0, 0, 0])];
  const entries = movedReaders(readers, [op], written, 0);
  assert.equal(entries.length, 1);
  assert.equal(entries[0].formula, "A5");
  assert.deepEqual(entries[0].reads, [[0, 0, 4, 4]]);
  assert.equal(entries[0].marked, true);
});

test("a row op moves a formula and its reads, and leaves the page's", () => {
  const readers = [
    reader("gone", 0, [0, 0, 5, 5]),
    reader("kept", 4, [0, 0, 0, 0], [0, 0, 0, 5]),
  ];
  const op = { op: "deleteRows", row: 0, count: 1 };
  const entries = movedReaders(readers, [op], none, 0);
  assert.deepEqual(
    entries.map((entry) => entry.cell),
    ["kept"],
  );
  assert.deepEqual(entries[0].at, { column: 1, row: 3 });
  assert.deepEqual(entries[0].reads, [[0, 0, 0, 4]]);
  assert.deepEqual(entries[0].moves, [op]);
  assert.deepEqual(readers[1].at, { column: 1, row: 4 });
  assert.deepEqual(readers[1].moves, []);
});

test("a row op of another sheet moves the formula's text alone", () => {
  const op = { op: "deleteRows", row: 0, count: 1, otherSheet: true };
  const [entry] = movedReaders([reader("a", 0, [0, 0, 0, 0])], [op], none, 0);
  assert.deepEqual(entry.at, { column: 1, row: 0 });
  assert.deepEqual(entry.reads, [[0, 0, 0, 0]]);
  assert.deepEqual(entry.moves, [op]);
  assert.equal(entry.marked, true);
});
