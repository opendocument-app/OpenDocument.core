import assert from "node:assert/strict";
import { test } from "node:test";

import { LIMIT, ReadBlock, Utterance } from "../src/read-aloud/utterances.ts";

/// A block of pieces of these texts; no node of it is looked into.
function block(...texts: string[]): ReadBlock {
  const made = new ReadBlock({} as Element);
  texts.forEach((text) => made.add({} as Node, text));
  return made;
}

test("a long block is cut at the end of a sentence", () => {
  const sentence = "Word " + "word ".repeat(99).trim() + ". ";
  const long = block(sentence.repeat(3));
  const first = new Utterance(long);
  assert.equal(first.text, sentence);
  assert.equal(new Utterance(long, first.to).text, sentence);
});

test("so it is without a segmenter", () => {
  const sentence = "Word " + "word ".repeat(99).trim() + ". ";
  const own = Object.getOwnPropertyDescriptor(Intl, "Segmenter")!;
  Object.defineProperty(Intl, "Segmenter", { ...own, value: undefined });
  try {
    assert.equal(new Utterance(block(sentence.repeat(3))).text, sentence);
  } finally {
    Object.defineProperty(Intl, "Segmenter", own);
  }
});

test("without a sentence it is cut after a word", () => {
  const first = new Utterance(block("x" + "abc ".repeat(400)));
  assert.ok(first.text.endsWith("abc "));
  assert.ok(first.to > LIMIT - 4);
});

test("without a word it is cut at the limit, but not in a pair", () => {
  assert.equal(new Utterance(block("x".repeat(2 * LIMIT))).to, LIMIT);
  const pairs = "x" + "\u{1f600}".repeat(LIMIT);
  assert.equal(new Utterance(block(pairs)).to, LIMIT - 1);
});

test("lines are joined by a space, but not after a hyphen", () => {
  const joined = block("one ", "two-");
  joined.join(block("three"));
  joined.join(block("four."));
  assert.equal(joined.text, "one two-three four.");
  assert.deepEqual(
    joined.pieces.map((piece) => [piece.node !== null, piece.begin, piece.end]),
    [
      [true, 0, 4],
      [true, 4, 8],
      [true, 8, 13],
      [false, 13, 14],
      [true, 14, 19],
    ],
  );
});
