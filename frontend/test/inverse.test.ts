import assert from "node:assert/strict";
import { test } from "node:test";

import "./base.ts";
import {
  inverseOf,
  invertOp,
  redoOf,
} from "../src/document-editor/session/inverse.ts";
import { continuations, merges } from "../src/document-editor/steps.ts";
import type { Step } from "../src/document-editor/steps.ts";
import type { Op } from "../src/odr.ts";

function step(...ops: Op[]): Step {
  return { ops, apply() {}, revert() {} };
}

test("the inverse of an inverse is the op", () => {
  const ops: Op[] = [
    { op: "setText", id: 1, from: "a", text: "b" },
    { op: "deleteText", id: 1, offset: 2, text: "c" },
    { op: "moveSlide", page: 4, from: 0, index: 2 },
    { op: "setFrameBox", id: 1, from: { x: "1cm" }, box: { x: "2cm" } },
    { op: "setListStart", id: 1, from: null, start: 3 },
    { op: "splitParagraph", paragraph: 1, after: 2, id: "7:1" },
    { op: "splitParagraph", paragraph: 1, id: "7:1" },
  ];
  ops.forEach((op) => {
    assert.deepEqual(invertOp(invertOp(op)!), op);
  });
});

test("a merge splits after the run its paragraph ended with", () => {
  const merge: Op = { op: "mergeParagraph", paragraph: 1, next: 5 };
  merges.set(merge, 3);
  assert.deepEqual(invertOp(merge), {
    op: "splitParagraph",
    paragraph: 1,
    after: 3,
    id: 5,
  });
});

test("steps are taken back last first, and not where one op has no inverse", () => {
  const steps = [
    step({ op: "insertRun", after: 1, id: "7:1", text: "" }),
    step(
      { op: "insertText", id: "7:1", offset: 0, text: "a" },
      { op: "removeElement", id: 1 },
    ),
  ];
  assert.deepEqual(inverseOf(steps), [
    { op: "restoreElement", id: 1 },
    { op: "deleteText", id: "7:1", offset: 0, text: "a" },
    { op: "removeElement", id: "7:1" },
  ]);
  const joins: Op = { op: "setListStart", id: 1, from: 1, start: null };
  continuations.add(joins);
  assert.equal(inverseOf([...steps, step(joins)]), null);
});

test("list changes side by side are taken back in their order", () => {
  const listing = (id: number, list: object | null, from: object | null) => ({
    op: "setParagraphList",
    id,
    from,
    list,
  });
  const outer = { type: "ordered", level: 0 };
  const nested = { type: "ordered", level: 1 };
  assert.deepEqual(
    inverseOf([
      step({ op: "insertText", id: 9, offset: 0, text: "a" }),
      step(listing(1, null, outer), listing(2, null, nested)),
      step(listing(2, outer, null)),
    ]),
    [
      listing(2, null, outer),
      listing(1, outer, null),
      listing(2, nested, null),
      { op: "deleteText", id: 9, offset: 0, text: "a" },
    ],
  );
});

test("a redo brings back what a step made, but no rows a delete took", () => {
  assert.deepEqual(
    redoOf([step({ op: "insertParagraph", after: 1, id: "7:1" })]),
    [{ op: "restoreElement", id: "7:1" }],
  );
  assert.equal(
    redoOf([step({ op: "insertRows", id: 1, row: 0, count: 1 })]),
    null,
  );
});
