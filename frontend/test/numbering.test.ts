import assert from "node:assert/strict";
import { test } from "node:test";

import { Counter } from "../src/document-editor/numbering.ts";
import type { ListLevel } from "../src/document-editor/numbering.ts";

function level(format: ListLevel["format"], start: number, label = "%1") {
  return { format, start, label };
}

test("a number is written in its format", () => {
  const shown = (format: ListLevel["format"], number: number) =>
    new Counter().advance(0, level(format, number));
  assert.equal(shown("decimal_zero", 9), "09");
  assert.equal(shown("decimal_zero", 10), "10");
  assert.equal(shown("letter_lower", 26), "z");
  assert.equal(shown("letter_upper", 27), "AA");
  assert.equal(shown("letter_lower", 703), "aaa");
  assert.equal(shown("roman_lower", 1994), "mcmxciv");
  assert.equal(shown("roman_upper", 4000), "4000");
});

test("a deeper level starts again after a higher one counts", () => {
  const counter = new Counter();
  const top = level("decimal", 1, "%1.");
  const below = level("letter_lower", 1, "\x01\x01.\x01\x02)");
  assert.equal(counter.advance(0, top), "1.");
  assert.equal(counter.advance(1, below), "1.a)");
  assert.equal(counter.advance(1, below), "1.b)");
  assert.equal(counter.advance(0, top), "2.");
  assert.equal(counter.advance(1, below), "2.a)");
});

test("a level that was not counted yet shows where it starts", () => {
  const counter = new Counter();
  counter.start(0, level("roman_upper", 4));
  assert.equal(counter.advance(1, level("decimal", 1, "%1.%2")), "IV.1");
});

test("a bullet is its glyph, whatever that is", () => {
  assert.equal(new Counter().advance(0, level("bullet", 1, "%1")), "%1");
});
