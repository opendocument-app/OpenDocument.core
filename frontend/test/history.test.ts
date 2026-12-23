import assert from "node:assert/strict";
import { beforeEach, test } from "node:test";

import {
  add,
  amend,
  commit,
  forget,
  pending,
  redo,
  undo,
} from "../src/pdf-annotation/history.ts";
import type { Entry } from "../src/pdf-annotation/types.ts";

function entry(id: number): Entry {
  return { id, type: "erase", page: 0, saved: `${id} 0` };
}

function ids() {
  return pending.map((e) => e.id);
}

beforeEach(() => {
  forget();
});

test("undo and redo step through the changes and stop at the ends", () => {
  add(entry(1));
  add(entry(2));
  assert.ok(undo());
  assert.deepEqual(ids(), [1]);
  assert.ok(undo());
  assert.ok(!undo());
  assert.deepEqual(ids(), []);
  assert.ok(redo());
  assert.ok(redo());
  assert.ok(!redo());
  assert.deepEqual(ids(), [1, 2]);
});

test("a change drops what was undone", () => {
  add(entry(1));
  undo();
  add(entry(2));
  assert.ok(!redo());
  assert.deepEqual(ids(), [2]);
});

test("what a gesture goes on to change is undone with its start", () => {
  add(entry(1));
  add(entry(2));
  commit([entry(2)]);
  amend([]);
  assert.ok(undo());
  assert.deepEqual(ids(), [1, 2]);
});

test("there is something to forget while a step can be redone", () => {
  add(entry(1));
  undo();
  assert.ok(forget());
  assert.ok(!forget());
  assert.ok(!redo());
});
