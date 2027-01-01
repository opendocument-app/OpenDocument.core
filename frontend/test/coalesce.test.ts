import assert from "node:assert/strict";
import { test } from "node:test";

import { coalesce, texts } from "../src/document-editor/coalesce.ts";
import type { Op } from "../src/odr.ts";

function typed(id: string, before: string, offset: number, text: string) {
  const op: Op = { op: "insertText", id, offset, text };
  const after = before.slice(0, offset) + text + before.slice(offset);
  texts.set(op, { before, after });
  return op;
}

test("typing into one run is one setText over all of it", () => {
  assert.deepEqual(
    coalesce([typed("7:1", "ab", 2, "c"), typed("7:1", "abc", 3, "d")]),
    [{ op: "setText", id: "7:1", from: "ab", text: "abcd" }],
  );
});

test("a run created and typed into is one insert, the step's op as it was", () => {
  const insert: Op = { op: "insertRun", after: 1, id: "7:1", text: "a" };
  const text = typed("7:1", "a", 1, "b");
  assert.deepEqual(coalesce([insert, text]), [{ ...insert, text: "ab" }]);
  assert.equal(insert.text, "a");
});

test("text folds past a mark on its run", () => {
  const mark: Op = {
    op: "setTextStyle",
    id: "7:1",
    from: { bold: false },
    style: { bold: true },
  };
  assert.deepEqual(
    coalesce([typed("7:1", "", 0, "a"), mark, typed("7:1", "a", 1, "b")]),
    [{ op: "setText", id: "7:1", from: "", text: "ab" }, mark],
  );
});

test("a run put beside another keeps the text before it apart", () => {
  const beside: Op = { op: "insertRun", after: "7:1", id: "7:2", text: "x" };
  const first = typed("7:1", "", 0, "a");
  const second = typed("7:1", "a", 1, "b");
  assert.deepEqual(coalesce([first, beside, second]), [first, beside, second]);
});

test("two styles keep the first old value and the last new one", () => {
  const style = (from: object, to: object): Op => ({
    op: "setParagraphStyle",
    id: 1,
    from,
    style: to,
  });
  assert.deepEqual(
    coalesce([
      style({ align: "left" }, { align: "right" }),
      style(
        { align: "right", indent: null },
        { align: "center", indent: "1cm" },
      ),
    ]),
    [
      style(
        { align: "left", indent: null },
        { align: "center", indent: "1cm" },
      ),
    ],
  );
});

test("text that is back to what it was is no edit", () => {
  const erase: Op = { op: "deleteText", id: "7:1", offset: 2, text: "c" };
  texts.set(erase, { before: "abc", after: "ab" });
  assert.deepEqual(coalesce([typed("7:1", "ab", 2, "c"), erase]), []);
});

const split = (paragraph: number, after: number | string, id: string): Op => ({
  op: "splitParagraph",
  paragraph,
  after,
  id,
});
const merge = (paragraph: number | string, next: string): Op => ({
  op: "mergeParagraph",
  paragraph,
  next,
});

test("a merge takes back the split before it, and one inside another", () => {
  const inner: Op = { op: "splitParagraph", paragraph: "7:1", id: "7:2" };
  const ops = [split(1, 2, "7:1"), inner, merge("7:1", "7:2"), merge(1, "7:1")];
  assert.deepEqual(coalesce(ops), []);
});

test("the run a split cut off stays, as later edits name it", () => {
  const run: Op = { op: "insertRun", after: 2, id: "7:1", text: "b" };
  assert.deepEqual(coalesce([run, split(1, 2, "7:2"), merge(1, "7:2")]), [run]);
});

test("a split stays where an edit in between names its paragraphs", () => {
  const style = (id: number | string): Op => ({
    op: "setParagraphStyle",
    id,
    from: { align: null },
    style: { align: "right" },
  });
  for (const between of [style(1), style("7:1"), split(1, 2, "7:3")]) {
    const ops = [split(1, 3, "7:1"), between, merge(1, "7:1")];
    assert.deepEqual(coalesce(ops), ops);
  }
});
