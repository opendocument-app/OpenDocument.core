import assert from "node:assert/strict";
import { test } from "node:test";

import { placeCells } from "../src/spreadsheet/spans.ts";
import type { Covering } from "../src/spreadsheet/spans.ts";

function cell(name: string, columns = 1, rows = 1) {
  return { cell: name, columns, rows };
}

test("a cell reaching down pushes the cells of the next row aside", () => {
  const covered: Covering<string>[] = [];
  assert.deepEqual(
    placeCells(0, [cell("a"), cell("b", 2, 2), cell("c")], covered),
    { line: ["a", "b", "b", "c"], columns: [0, 1, 3] },
  );
  assert.deepEqual(placeCells(1, [cell("d"), cell("e")], covered), {
    line: ["d", "b", "b", "e"],
    columns: [0, 3],
  });
  assert.deepEqual(placeCells(2, [cell("f"), cell("g")], covered), {
    line: ["f", "g"],
    columns: [0, 1],
  });
});

test("a cell reaching down covers the end of a row that writes none there", () => {
  const covered: Covering<string>[] = [];
  placeCells(0, [cell("a"), cell("b", 1, 2)], covered);
  assert.deepEqual(placeCells(1, [cell("c")], covered), {
    line: ["c", "b"],
    columns: [0],
  });
});
