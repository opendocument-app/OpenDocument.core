import assert from "node:assert/strict";
import { test } from "node:test";

import {
  clipboardText,
  columnName,
  toNumber,
} from "../src/spreadsheet/notation.ts";

test("the letters of a column carry over after Z", () => {
  assert.deepEqual([0, 25, 26, 51, 52, 701, 702, 16383].map(columnName), [
    "A",
    "Z",
    "AA",
    "AZ",
    "BA",
    "ZZ",
    "AAA",
    "XFD",
  ]);
});

test("the last separator of a number is the decimal one", () => {
  assert.equal(toNumber("1,234.56"), 1234.56);
  assert.equal(toNumber("1.234,56"), 1234.56);
  assert.equal(toNumber("-0,5"), -0.5);
  assert.equal(toNumber("1.5E+3"), 1500);
  assert.equal(toNumber("12 €"), 12);
  assert.ok(Number.isNaN(toNumber("")));
});

test("the clipboard quotes only what would break its fields", () => {
  assert.equal(clipboardText("a, b"), "a, b");
  assert.equal(clipboardText("a\nb"), '"a\nb"');
  assert.equal(clipboardText('say "hi"'), '"say ""hi"""');
});
