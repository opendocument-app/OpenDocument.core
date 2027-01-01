import assert from "node:assert/strict";
import { test } from "node:test";

import "./base.ts";
import { isPenWidth } from "../src/editing/pen.ts";

test("a pen is as wide as the core writes a line", () => {
  for (const width of ["2pt", ".5mm", "0.0001pt", "1584pt", "22in"]) {
    assert.ok(isPenWidth(width), width);
  }
  for (const width of [
    "0pt",
    "0.00001pt",
    "1584.1pt",
    "23in",
    `1${"0".repeat(30)}pt`,
    "2.pt",
    "2%",
    "-2pt",
    "2",
  ]) {
    assert.ok(!isPenWidth(width), width);
  }
});
