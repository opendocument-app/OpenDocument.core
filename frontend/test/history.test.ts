import assert from "node:assert/strict";
import { beforeEach, test } from "node:test";

import "./base.ts";
import type { Annotations } from "../src/pdf-annotation/annotations.ts";
import { History } from "../src/pdf-annotation/history.ts";
import type { Entry } from "../src/pdf-annotation/types.ts";

let history: History;

function entry(id: number): Entry {
  return { id, type: "erase", page: 0, saved: `${id} 0` };
}

function ids() {
  return history.pending.map((e) => e.id);
}

beforeEach(() => {
  history = new History({} as Annotations);
});

test("undo and redo step through the changes and stop at the ends", () => {
  history.add(entry(1));
  history.add(entry(2));
  assert.ok(history.undo());
  assert.deepEqual(ids(), [1]);
  assert.ok(history.undo());
  assert.ok(!history.undo());
  assert.deepEqual(ids(), []);
  assert.ok(history.redo());
  assert.ok(history.redo());
  assert.ok(!history.redo());
  assert.deepEqual(ids(), [1, 2]);
});

test("a change drops what was undone", () => {
  history.add(entry(1));
  history.undo();
  history.add(entry(2));
  assert.ok(!history.redo());
  assert.deepEqual(ids(), [2]);
});

test("what a gesture goes on to change is undone with its start", () => {
  history.add(entry(1));
  history.add(entry(2));
  history.commit([entry(2)]);
  history.amend([]);
  assert.ok(history.undo());
  assert.deepEqual(ids(), [1, 2]);
});

test("there is something to forget while a step can be redone", () => {
  history.add(entry(1));
  history.undo();
  assert.ok(history.forget());
  assert.ok(!history.forget());
  assert.ok(!history.redo());
});
