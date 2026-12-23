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
