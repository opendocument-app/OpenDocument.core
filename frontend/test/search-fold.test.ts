import assert from "node:assert/strict";
import { test } from "node:test";

import { count, find, fold, foldWithMap } from "../src/search/fold.ts";

test("case and diacritics fold away, and every space is one", () => {
  const text = "\u{c9}t\u{c9}\u{a0}x\ty";
  assert.equal(foldWithMap(text).text, "ete x y");
  assert.equal(fold(text), "ete x y");
});

test("a new line ends a block of a chunk's text, and is a space in a node", () => {
  assert.equal(fold("A\nb"), "a\nb");
  assert.equal(foldWithMap("A\nb").text, "a b");
});

test("a match maps back where a character folds to several, or to none", () => {
  // a syllable of three, a mark on its own, and a pair of surrogates
  const folded = foldWithMap("\u{ac01}e\u{301}\u{1f600}z");
  assert.equal(folded.text, "\u{1100}\u{1161}\u{11a8}e\u{1f600}z");
  assert.deepEqual(folded.map, [0, 0, 0, 1, 3, 3, 5, 6]);
});

test("a match does not end within a syllable", () => {
  const text = foldWithMap("\u{ac01} \u{ac00}").text;
  const needle = foldWithMap("\u{ac00}").text;
  assert.equal(find(text, needle, 0), 4);
  assert.equal(count(text, needle), 1);
});

test("hits do not overlap", () => {
  assert.equal(count("aaaa", "aa"), 2);
});
