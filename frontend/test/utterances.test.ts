import assert from "node:assert/strict";
import { test } from "node:test";

import { LIMIT, utteranceFrom } from "../src/read-aloud/utterances.ts";
import type { ReadBlock } from "../src/read-aloud/utterances.ts";

/// A block of pieces of these texts; no node of it is looked into.
function block(...texts: string[]): ReadBlock {
  let text = "";
  const pieces = texts.map((each) => {
    const begin = text.length;
    text += each;
    return { node: null, begin, end: text.length };
  });
  const node = {} as Node;
  return { owners: [null], text, pieces, first: node, last: node };
}

test("a long block is cut at the end of a sentence", () => {
  const sentence = "Word " + "word ".repeat(99).trim() + ". ";
  const long = block(sentence.repeat(3));
  const first = utteranceFrom(long, 0);
  assert.equal(first.text, sentence);
  assert.equal(utteranceFrom(long, first.to).text, sentence);
});

test("without a sentence it is cut after a word", () => {
  const first = utteranceFrom(block("x" + "abc ".repeat(400)), 0);
  assert.ok(first.text.endsWith("abc "));
  assert.ok(first.to > LIMIT - 4);
});

test("without a word it is cut at the limit, but not in a pair", () => {
  assert.equal(utteranceFrom(block("x".repeat(2 * LIMIT)), 0).to, LIMIT);
  const pairs = "x" + "\u{1f600}".repeat(LIMIT);
  assert.equal(utteranceFrom(block(pairs), 0).to, LIMIT - 1);
});

test("a piece cut in two states where in its node it goes on", () => {
  const long = block("a".repeat(LIMIT - 10), "b".repeat(30));
  const rest = utteranceFrom(long, utteranceFrom(long, 0).to);
  assert.equal(rest.pieces.length, 1);
  assert.deepEqual(
    [rest.pieces[0].begin, rest.pieces[0].end, rest.pieces[0].offset],
    [0, 20, 10],
  );
});
