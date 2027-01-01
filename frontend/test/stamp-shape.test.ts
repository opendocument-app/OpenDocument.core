import assert from "node:assert/strict";
import { test } from "node:test";

import {
  adjusted,
  adjustment,
  placement,
  stampOf,
} from "../src/pdf-annotation/marks/stamp-shape.ts";
import type { Box, Size } from "../src/pdf-annotation/types.ts";

const page: Size = [600, 800];
const stamp = stampOf([[10, 20, 110, 70]]);

test("a stamp starts at the origin", () => {
  assert.deepEqual(stamp, {
    strokes: [[0, 0, 100, 50]],
    width: 100,
    height: 50,
  });
});

test("what is no strokes of points is refused", () => {
  assert.throws(() => stampOf([]));
  assert.throws(() => stampOf([[1]]));
  assert.throws(() => stampOf([[1, 2, 3]]));
  assert.throws(() => stampOf([[1, NaN]]));
});

test("a tap centres the stamp at the width of a tap", () => {
  assert.deepEqual(placement(stamp, [300, 400], [301, 401], page, 200), {
    x: 200,
    y: 350,
    scale: 2,
  });
});

test("a tap at the edge keeps the stamp on the page", () => {
  assert.deepEqual(placement(stamp, [0, 800], [0, 800], page, 200), {
    x: 0,
    y: 700,
    scale: 2,
  });
});

test("a drag fits the stamp into its box, from where it started", () => {
  assert.deepEqual(placement(stamp, [300, 400], [100, 200], page, 200), {
    x: 100,
    y: 300,
    scale: 2,
  });
});

test("a drag along a line states only a width", () => {
  assert.equal(placement(stamp, [0, 0], [300, 1], page, 200).scale, 3);
});

test("a stamp with no height still has a size", () => {
  const line = stampOf([[0, 0, 100, 0]]);
  assert.equal(placement(line, [300, 400], [300, 400], page, 200).scale, 2);
});

function dragged(box: Box, by: number[], corner: string | null) {
  const change = adjustment(box, page, by, corner);
  return change && adjusted([box], change)[0];
}

test("a moved stamp stops at the edge of the page", () => {
  assert.deepEqual(dragged([10, 10, 110, 60], [5, 7], null), [15, 17, 115, 67]);
  assert.deepEqual(
    dragged([10, 10, 110, 60], [-50, 5000], null),
    [0, 750, 100, 800],
  );
});

test("a corner sizes the stamp from the opposite one", () => {
  assert.deepEqual(
    dragged([10, 10, 110, 60], [100, 50], "se"),
    [10, 10, 210, 110],
  );
  assert.deepEqual(
    dragged([100, 100, 200, 150], [-100, -50], "nw"),
    [0, 50, 200, 150],
  );
});

test("a corner takes the stamp neither off the page nor to nothing", () => {
  assert.deepEqual(
    dragged([500, 0, 550, 50], [500, 500], "se"),
    [500, 0, 600, 100],
  );
  const small = dragged([0, 0, 30, 40], [-500, -500], "se")!;
  assert.ok(Math.abs(Math.hypot(small[2], small[3]) - 12) < 1e-9);
});

test("a dot has no size to change", () => {
  assert.equal(adjustment([5, 5, 5, 5], page, [9, 9], "se"), null);
});
