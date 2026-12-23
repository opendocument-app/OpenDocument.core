import assert from "node:assert/strict";
import { test } from "node:test";

import {
  extentOf,
  quarterTurns,
  touches,
  unturned,
} from "../src/pdf-annotation/geometry.ts";
import type { PendingMark, Point } from "../src/pdf-annotation/types.ts";

test("degrees either way are quarter turns clockwise", () => {
  assert.equal(quarterTurns(90), 1);
  assert.equal(quarterTurns(-90), 3);
  assert.equal(quarterTurns(450), 1);
  assert.equal(quarterTurns(-720), 0);
});

test("the top left of a turned page is another corner as rendered", () => {
  const corner: Point = [0, 0];
  assert.deepEqual(unturned(corner, 0, 100, 200), [0, 0]);
  assert.deepEqual(unturned(corner, 1, 100, 200), [0, 200]);
  assert.deepEqual(unturned(corner, 2, 100, 200), [100, 200]);
  assert.deepEqual(unturned(corner, 3, 100, 200), [100, 0]);
});

test("an extent covers every stroke", () => {
  assert.deepEqual(
    extentOf([
      [5, 1, 7, 9],
      [2, 3],
    ]),
    [2, 1, 7, 9],
  );
});

function ink(strokes: number[][]): PendingMark {
  return { id: 1, page: 0, type: "ink", strokes, color: [0, 0, 0], width: 2 };
}

test("the eraser takes a line it crosses between two samples", () => {
  const mark = ink([[0, 0, 100, 0]]);
  assert.ok(touches(mark, [50, -50], [50, 50], 1));
  assert.ok(!touches(mark, [150, -50], [150, 50], 1));
});

test("the eraser reaches half the pen's width further", () => {
  const mark = ink([[0, 0, 100, 0]]);
  assert.ok(touches(mark, [50, 6], [50, 6], 5));
  assert.ok(!touches(mark, [50, 6.5], [50, 6.5], 5));
});

test("a stroke of one point is a dot", () => {
  assert.ok(touches(ink([[10, 10]]), [10, 12], [10, 12], 1));
  assert.ok(!touches(ink([[10, 10]]), [10, 13], [10, 13], 1));
});

test("the eraser takes a highlight from inside it", () => {
  const mark: PendingMark = {
    id: 1,
    page: 0,
    type: "highlight",
    boxes: [[0, 0, 100, 40]],
    color: [1, 1, 0],
  };
  assert.ok(touches(mark, [50, 20], [50, 20], 1));
  assert.ok(touches(mark, [50, 41], [50, 41], 1));
  assert.ok(!touches(mark, [50, 42], [50, 42], 1));
});
