import assert from "node:assert/strict";
import { test } from "node:test";

import { characterOffset, textDifference } from "../src/editing/text.ts";
import { offsetBefore, shiftedBy } from "../src/plain-text/ops.ts";

test("a repeated character is put in once", () => {
  assert.deepEqual(textDifference("aa", "aaa"), {
    offset: 2,
    deleted: "",
    inserted: "a",
  });
});

test("a difference does not cut a pair of surrogates", () => {
  // they share their first half
  assert.deepEqual(textDifference("x\u{1f600}y", "x\u{1f601}y"), {
    offset: 1,
    deleted: "\u{1f600}",
    inserted: "\u{1f601}",
  });
  // they share their second half
  assert.deepEqual(textDifference("\u{1f600}", "\u{1fa00}"), {
    offset: 0,
    deleted: "\u{1f600}",
    inserted: "\u{1fa00}",
  });
});

test("a delete steps over a pair whole, and stops at the ends", () => {
  assert.equal(characterOffset("a\u{1f600}", 3, -1), 1);
  assert.equal(characterOffset("a\u{1f600}", 1, 1), 3);
  assert.equal(characterOffset("a", 1, 1), 1);
  assert.equal(characterOffset("a", 0, -1), 0);
});

test("a caret stays by its text as another edits", () => {
  const insert = { op: "insertText", offset: 2, text: "xy" };
  assert.equal(shiftedBy(insert, 2), 2);
  assert.equal(shiftedBy(insert, 3), 5);
  const remove = { op: "deleteText", offset: 2, text: "xyz" };
  assert.equal(shiftedBy(remove, 3), 2);
  assert.equal(shiftedBy(remove, 6), 3);
  assert.equal(shiftedBy(remove, null), null);
});

test("an offset in composed text is the place it goes to", () => {
  const written = { offset: 2, deleted: "o", inserted: "abc" };
  assert.equal(offsetBefore(1, written), 1);
  assert.equal(offsetBefore(4, written), 2);
  assert.equal(offsetBefore(5, written), 3);
});
