import assert from "node:assert/strict";
import { test } from "node:test";

import { firstFamily } from "../src/fonts/font-family.ts";

test("the first family ends at a comma, but not at a quoted one", () => {
  assert.equal(firstFamily(" Liberation Sans , serif"), "Liberation Sans");
  assert.equal(firstFamily('"Foo, Bar", serif'), "Foo, Bar");
  assert.equal(firstFamily("'Foo', serif"), "Foo");
});

test("no value names no family", () => {
  assert.equal(firstFamily(""), "");
  assert.equal(firstFamily(null), "");
  assert.equal(firstFamily(undefined), "");
});

test("an escape stands for its character", () => {
  assert.equal(firstFamily('"a\\"b"'), 'a"b');
  assert.equal(firstFamily("\\41 rial"), "Arial");
  assert.equal(firstFamily('"\\1F600"'), "\u{1F600}");
});

test("an escape that is no character is replaced", () => {
  assert.equal(firstFamily('"\\0 a"'), "\u{fffd}a");
  assert.equal(firstFamily('"\\d800 a"'), "\u{fffd}a");
  assert.equal(firstFamily('"\\110000 a"'), "\u{fffd}a");
});
