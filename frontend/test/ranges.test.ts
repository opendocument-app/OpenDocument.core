import assert from "node:assert/strict";
import { test } from "node:test";

import {
  cutsArray,
  movedIndex,
  movedPosition,
  movedSpan,
  runsOf,
  spread,
} from "../src/sheet-editor/ranges.ts";

test("a row moves with what is inserted ahead of it", () => {
  const op = { op: "insertRows", row: 2, count: 3 };
  assert.equal(movedIndex(op, 1), 1);
  assert.equal(movedIndex(op, 2), 5);
});

test("a deleted column goes nowhere, one past it moves back", () => {
  const op = { op: "deleteColumns", column: 1, count: 2 };
  assert.equal(movedIndex(op, 2), null);
  assert.equal(movedIndex(op, 3), 1);
});

test("a span keeps what a delete leaves of it", () => {
  const op = { op: "deleteRows", row: 2, count: 2 };
  assert.deepEqual(movedSpan(op, 0, 5), [0, 3]);
  assert.deepEqual(movedSpan(op, 3, 5), [2, 3]);
  assert.deepEqual(movedSpan(op, 0, 2), [0, 1]);
  assert.equal(movedSpan(op, 2, 3), null);
  assert.deepEqual(movedSpan(op, 4, Infinity), [2, Infinity]);
});

test("a position follows the ops of its own sheet alone", () => {
  const ops = [
    { op: "insertRows", sheet: 0, row: 0, count: 2 },
    { op: "deleteColumns", sheet: 1, column: 0, count: 9 },
    { op: "setCell", sheet: 0, column: 0, row: 0 },
    { op: "deleteColumns", sheet: 0, column: 0, count: 1 },
  ];
  assert.deepEqual(movedPosition(ops, 0, { column: 3, row: 1 }), {
    column: 2,
    row: 3,
  });
  assert.equal(movedPosition(ops, 0, { column: 0, row: 1 }), null);
});

test("an edit cuts an array's range only part way through it", () => {
  const entry = { at: { column: 0, row: 2 }, array: { columns: 1, rows: 3 } };
  assert.equal(cutsArray(entry, "row", 2, 1, true), false);
  assert.equal(cutsArray(entry, "row", 3, 1, true), true);
  assert.equal(cutsArray(entry, "row", 5, 1, true), false);
  assert.equal(cutsArray(entry, "row", 2, 3, false), false);
  assert.equal(cutsArray(entry, "row", 4, 3, false), true);
  assert.equal(cutsArray(entry, "row", 0, 2, false), false);
  assert.equal(cutsArray({ ...entry, array: null }, "row", 3, 1, true), false);
});

test("a single row of an array's result repeats, past it is #N/A", () => {
  const row = {
    columns: 2,
    rows: 1,
    cells: [
      { type: "number" as const, number: 1 },
      { type: "number" as const, number: 2 },
    ],
  };
  assert.deepEqual(spread(row, 1, 4), { type: "number", number: 2 });
  assert.deepEqual(spread(row, 2, 0), { type: "error", text: "#N/A" });
});

test("rows become runs, the last first", () => {
  assert.deepEqual(runsOf([5, 1, 2, 0, 7]), [
    { index: 7, count: 1 },
    { index: 5, count: 1 },
    { index: 0, count: 3 },
  ]);
});
