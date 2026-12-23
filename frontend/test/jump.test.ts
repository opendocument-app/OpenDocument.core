import assert from "node:assert/strict";
import { test } from "node:test";

import { jumpTarget } from "../src/spreadsheet/jump.ts";
import type { JumpSheet } from "../src/spreadsheet/jump.ts";

/// A sheet of @p lines, whose rows show in the order @p shown.
function sheetOf(lines: string[], shown?: number[]): JumpSheet {
  const order = shown || lines.map((line, row) => row);
  return {
    content: { columns: lines[0].length, rows: lines.length },
    edge: { column: 99, row: 999 },
    isFilled: (column, row) => (lines[row]?.[column] ?? ".") !== ".",
    placeOf: (row) => (order.includes(row) ? order.indexOf(row) : row),
    rowAt: (place) => order[place] ?? place,
  };
}

test("a jump ends at the last filled cell before a gap", () => {
  const sheet = sheetOf(["xxx.x"]);
  assert.deepEqual(jumpTarget(sheet, { column: 0, row: 0 }, [1, 0]), {
    column: 2,
    row: 0,
  });
});

test("a jump over a gap ends at the next filled cell", () => {
  const sheet = sheetOf(["xxx.x"]);
  assert.deepEqual(jumpTarget(sheet, { column: 2, row: 0 }, [1, 0]), {
    column: 4,
    row: 0,
  });
});

test("a jump with nothing ahead goes to the edge", () => {
  const sheet = sheetOf(["x..", "..."]);
  const at = { column: 0, row: 0 };
  assert.deepEqual(jumpTarget(sheet, at, [1, 0]), { column: 99, row: 0 });
  assert.deepEqual(jumpTarget(sheet, at, [0, 1]), { column: 0, row: 999 });
  assert.deepEqual(jumpTarget(sheet, { column: 2, row: 1 }, [-1, 0]), {
    column: 0,
    row: 1,
  });
});

test("a jump off the sheet stays", () => {
  const at = { column: 0, row: 0 };
  assert.deepEqual(jumpTarget(sheetOf(["x"]), at, [0, -1]), at);
});

test("a jump follows the rows as a sort shows them", () => {
  const sheet = sheetOf(["x", "x", "."], [1, 2, 0]);
  assert.deepEqual(jumpTarget(sheet, { column: 0, row: 1 }, [0, 1]), {
    column: 0,
    row: 0,
  });
});
