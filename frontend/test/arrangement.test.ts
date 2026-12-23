import assert from "node:assert/strict";
import { test } from "node:test";

import {
  arranged,
  changes,
  takesLast,
} from "../src/pdf-annotation/arrangement.ts";
import type { Entry, PageChange } from "../src/pdf-annotation/types.ts";

function ops(...list: PageChange[]): Entry[] {
  return list.map((op, i) => ({ ...op, id: i + 1, type: "page" }));
}

test("each op counts on what the ones before it left", () => {
  const slots = arranged(
    [0, 1, 2],
    ops(
      { op: "remove", index: 0 },
      { op: "insert", index: 1 },
      { op: "move", index: 0, to: 2 },
      { op: "rotate", index: 2, degrees: 90 },
      { op: "rotate", index: 2, degrees: 90 },
    ),
  );
  assert.deepEqual(slots, [
    { blank: 2, rotate: 0 },
    { page: 2, rotate: 0 },
    { page: 1, rotate: 180 },
  ]);
});

test("a page is inserted past the last one, but not removed there", () => {
  assert.ok(changes(2, { op: "insert", index: 2 }));
  assert.throws(() => changes(2, { op: "insert", index: 3 }), RangeError);
  assert.throws(() => changes(2, { op: "remove", index: 2 }), RangeError);
  assert.throws(() => changes(2, { op: "move", index: 0, to: 2 }), RangeError);
  assert.throws(() => changes(2, { op: "remove", index: 0.5 }), RangeError);
});

test("a page turns by quarters, and a full turn is no change", () => {
  assert.ok(changes(1, { op: "rotate", index: 0, degrees: -90 }));
  assert.ok(!changes(1, { op: "rotate", index: 0, degrees: 360 }));
  assert.throws(
    () => changes(1, { op: "rotate", index: 0, degrees: 45 }),
    RangeError,
  );
});

test("a move to where the page is changes nothing", () => {
  assert.ok(!changes(2, { op: "move", index: 1, to: 1 }));
});

test("the last page of the document stays, a blank one goes", () => {
  const slots = arranged([0], ops({ op: "insert", index: 1 }));
  assert.ok(takesLast(slots, { op: "remove", index: 0 }));
  assert.ok(!takesLast(slots, { op: "remove", index: 1 }));
  assert.ok(!takesLast(slots, { op: "rotate", index: 0, degrees: 90 }));
});
