import assert from "node:assert/strict";
import { test } from "node:test";

import {
  BLANK,
  compareKeys,
  NUMBER,
  TEXT,
} from "../src/spreadsheet/sort-order.ts";
import type { SortKey } from "../src/spreadsheet/sort-order.ts";

const keys: SortKey[] = [
  { rank: BLANK, value: "" },
  { rank: TEXT, value: "item 10" },
  { rank: NUMBER, value: 10 },
  { rank: TEXT, value: "item 9" },
  { rank: NUMBER, value: 9 },
];

function sorted(direction: number) {
  return [...keys]
    .sort((a, b) => compareKeys(a, b, direction))
    .map((key) => key.value);
}

test("numbers come ahead of text, and digits in text count as numbers", () => {
  assert.deepEqual(sorted(1), [9, 10, "item 9", "item 10", ""]);
});

test("blanks stay last downwards", () => {
  assert.deepEqual(sorted(-1), ["item 10", "item 9", 10, 9, ""]);
});
