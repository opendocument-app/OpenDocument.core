import assert from "node:assert/strict";
import { test } from "node:test";

import { findBounds } from "../src/spreadsheet/reflow.ts";
import type { CellState } from "../src/spreadsheet/reflow.ts";

function state(cell: string, blank: boolean, sized = true): CellState<string> {
  return { cell, blank, sized, nowrap: true };
}

test("text runs over blank cells up to the next filled one", () => {
  const line = [state("a", false), state("b", true), state("c", false)];
  findBounds(line);
  assert.deepEqual(
    line.map((entry) => [entry.bound, entry.stopped]),
    [
      ["c", false],
      ["c", false],
      [null, false],
    ],
  );
});

test("a blank column without a width stops the text ahead of it", () => {
  const line = [state("a", false), state("b", true, false), state("c", false)];
  findBounds(line);
  assert.equal(line[0].bound, null);
  assert.equal(line[0].stopped, true);
});
