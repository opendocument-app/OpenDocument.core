import assert from "node:assert/strict";
import { test } from "node:test";

import { joined, overInk } from "../src/pdf-annotation/marks/line-boxes.ts";

function box(left: number, top: number, right: number, bottom: number) {
  return { left, top, right, bottom };
}

test("the runs of a line become one box, whatever their order", () => {
  assert.deepEqual(
    joined([box(20, 0, 30, 10), box(0, 1, 10, 11), box(10, 0, 20, 10)]),
    [box(0, 0, 30, 11)],
  );
});

test("lines set tight stay apart", () => {
  const lines = [box(0, 0, 50, 10), box(0, 9, 50, 19)];
  assert.deepEqual(joined(lines), lines);
});

test("a gap in a line leaves two boxes", () => {
  assert.equal(joined([box(0, 0, 10, 10), box(12, 0, 20, 10)]).length, 2);
});

test("a box grows to the glyphs over it, not to another line's", () => {
  const line = box(0, 0, 50, 10);
  assert.deepEqual(overInk(line, [box(10, 2, 15, 13)]), [0, 13]);
  assert.deepEqual(overInk(line, [box(10, 20, 15, 30)]), [0, 10]);
  assert.deepEqual(overInk(line, [box(60, 2, 65, 13)]), [0, 10]);
});
