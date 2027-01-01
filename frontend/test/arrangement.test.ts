import assert from "node:assert/strict";
import { test } from "node:test";

import {
  arranged,
  changes,
  takesLast,
} from "../src/pdf-annotation/pages/arrangement.ts";
import { named } from "../src/indices.ts";
import type { Entry, PageChange } from "../src/pdf-annotation/types.ts";

function ops(...list: PageChange[]): Entry[] {
  return list.map((op, i) => ({ ...op, id: i + 1, type: "page" }));
}

test("each op counts on what the ones before it left", () => {
  const slots = arranged(
    [0, 1, 2],
    ops(
      { op: "remove", pages: [0] },
      { op: "insert", index: 1 },
      { op: "move", pages: [0], to: 2 },
      { op: "rotate", pages: [2], degrees: 90 },
      { op: "rotate", pages: [2], degrees: 90 },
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
  assert.throws(() => changes(2, { op: "remove", pages: [2] }), RangeError);
  assert.throws(
    () => changes(2, { op: "move", pages: [0], to: 2 }),
    RangeError,
  );
  assert.throws(() => changes(2, { op: "remove", pages: [0.5] }), RangeError);
});

test("a page turns by quarters, and a full turn is no change", () => {
  assert.ok(changes(1, { op: "rotate", pages: [0], degrees: -90 }));
  assert.ok(!changes(1, { op: "rotate", pages: [0], degrees: 360 }));
  assert.throws(
    () => changes(1, { op: "rotate", pages: [0], degrees: 45 }),
    RangeError,
  );
});

test("a move to where the page is changes nothing", () => {
  assert.ok(!changes(2, { op: "move", pages: [1], to: 1 }));
});

test("the last page of the document stays, a blank one goes", () => {
  const slots = arranged([0], ops({ op: "insert", index: 1 }));
  assert.ok(takesLast(slots, { op: "remove", pages: [0] }));
  assert.ok(!takesLast(slots, { op: "remove", pages: [1] }));
  assert.ok(!takesLast(slots, { op: "rotate", pages: [0], degrees: 90 }));
});

test("several pages go, turn and move as one op", () => {
  const all = [0, 1, 2, 3, 4];
  const pages = (op: PageChange) =>
    arranged(all, ops(op)).map((slot) => slot.page);
  assert.deepEqual(pages({ op: "remove", pages: [1, 3] }), [0, 2, 4]);
  assert.deepEqual(
    pages({ op: "move", pages: [1, 3], to: 0 }),
    [1, 3, 0, 2, 4],
  );
  assert.deepEqual(
    pages({ op: "move", pages: [0, 3], to: 3 }),
    [1, 2, 4, 0, 3],
  );
  assert.deepEqual(
    arranged([0, 1, 2], ops({ op: "rotate", pages: [0, 2], degrees: 90 })).map(
      (slot) => slot.rotate,
    ),
    [90, 0, 90],
  );
});

test("several pages end at the last place at most", () => {
  assert.ok(changes(4, { op: "move", pages: [0, 1], to: 2 }));
  assert.throws(
    () => changes(4, { op: "move", pages: [0, 1], to: 3 }),
    RangeError,
  );
  assert.throws(() => changes(2, { op: "remove", pages: [0, 2] }), RangeError);
});

test("no page, or several already there, is no change", () => {
  assert.ok(!changes(4, { op: "remove", pages: [] }));
  assert.ok(!changes(4, { op: "move", pages: [1, 2], to: 1 }));
  assert.ok(changes(4, { op: "move", pages: [1, 3], to: 1 }));
});

test("one page of the document stays when several go", () => {
  const slots = arranged([0, 1], ops({ op: "insert", index: 1 }));
  assert.ok(takesLast(slots, { op: "remove", pages: [0, 2] }));
  assert.ok(!takesLast(slots, { op: "remove", pages: [0, 1] }));
});

test("a call names one or a list, each once and in order", () => {
  assert.deepEqual(named(2), [2]);
  assert.deepEqual(named([10, 9, 10]), [9, 10]);
});

test("a copy is the page as it is turned, and a blank one is a new one", () => {
  const slots = arranged(
    [0, 1],
    ops(
      { op: "rotate", pages: [1], degrees: 90 },
      { op: "insert", index: 0 },
      { op: "copy", pages: [0, 2], to: 3 },
      { op: "rotate", pages: [4], degrees: 90 },
    ),
  );
  assert.deepEqual(slots, [
    { blank: 2, rotate: 0 },
    { page: 0, rotate: 0 },
    { page: 1, rotate: 90 },
    { blank: "3.0", rotate: 0 },
    { page: 1, rotate: 180 },
  ]);
  assert.ok(changes(2, { op: "copy", pages: [1], to: 2 }));
  assert.ok(!changes(2, { op: "copy", pages: [], to: 0 }));
  assert.throws(
    () => changes(2, { op: "copy", pages: [1], to: 3 }),
    RangeError,
  );
});

test("a page of another pdf does not stand in for the document's own", () => {
  const from = [{ source: "a", page: 4 }];
  const slots = arranged([0], ops({ op: "insert", index: 1, from }));
  assert.deepEqual(slots[1], { source: "a", page: 4, rotate: 0 });
  assert.ok(takesLast(slots, { op: "remove", pages: [0] }));
  assert.ok(!takesLast(slots, { op: "remove", pages: [1] }));
  assert.ok(!changes(1, { op: "insert", index: 0, from: [] }));
});
