import assert from "node:assert/strict";
import { test } from "node:test";

import {
  difference,
  movedIndex,
  movedSpan,
  overlaps,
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

test("a style of a row reaches every column of it", () => {
  assert.ok(
    overlaps(
      { op: "setRowStyle", row: 1 },
      { op: "setCellStyle", row: 1, column: 4 },
    ),
  );
  assert.ok(
    !overlaps(
      { op: "setRowStyle", row: 1 },
      { op: "setCellStyle", row: 2, column: 4 },
    ),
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
