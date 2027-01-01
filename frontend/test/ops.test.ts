import assert from "node:assert/strict";
import { test } from "node:test";

import type { Op } from "../src/odr.ts";
import { coalesced, inverseOf, overlaps } from "../src/sheet-editor/ops.ts";
import type { NamedSheet } from "../src/sheet-editor/ops.ts";

function sheet(name: string, id: number): NamedSheet {
  return {
    getAttribute: (attribute) =>
      attribute === "data-odr-sheet" ? String(id) : name,
  };
}

const one = sheet("one", 0);
const two = sheet("two", 1);

function setCell(sheet: number, from: number, value: number): Op {
  return { op: "setCell", sheet, column: 0, row: 0, from, value };
}

test("a style of a row reaches every column of it", () => {
  assert.ok(
    overlaps(
      { op: "setRowStyle", row: 1 },
      { op: "setCellStyle", row: 1, column: 4 },
    ),
  );
  assert.ok(
    !overlaps(
      { op: "setRowStyle", row: 1 },
      { op: "setCellStyle", row: 2, column: 4 },
    ),
  );
});

test("writes into one cell fold, and keep what the first replaced", () => {
  const written = new WeakMap<Op, string>();
  const last = setCell(0, 2, 3);
  written.set(last, "reads");
  const ops = coalesced(
    [
      { element: one, ops: [setCell(0, 1, 2)] },
      { element: one, ops: [last] },
    ],
    one,
    written,
  );
  assert.deepEqual(ops, [setCell(0, 1, 3)]);
  assert.equal(written.get(ops[0]), "reads");
});

test("no write folds across a row op", () => {
  const insert = { op: "insertRows", sheet: 0, row: 4, count: 1 };
  const ops = coalesced(
    [
      { element: one, ops: [setCell(0, 1, 2)] },
      { element: one, ops: [insert] },
      { element: one, ops: [setCell(0, 2, 3)] },
    ],
    null,
    new WeakMap(),
  );
  assert.deepEqual(ops, [setCell(0, 1, 2), insert, setCell(0, 2, 3)]);
});

test("no cell style folds across a row style over it", () => {
  const cell = (bold: boolean) => ({
    op: "setCellStyle",
    sheet: 0,
    column: 1,
    row: 1,
    from: { bold: !bold },
    style: { bold },
  });
  const row = (at: number) => ({
    op: "setRowStyle",
    sheet: 0,
    row: at,
    from: { bold: true },
    style: { bold: false },
  });
  const fold = (at: number) =>
    coalesced(
      [{ element: one, ops: [cell(true), row(at), cell(true)] }],
      null,
      new WeakMap(),
    ).length;
  assert.equal(fold(1), 3);
  assert.equal(fold(2), 2);
});

test("a sheet's log holds the row ops of the others, not their values", () => {
  const insert = { op: "insertRows", sheet: 1, row: 0, count: 1 };
  const history = [
    { element: two, ops: [setCell(1, 1, 2), insert] },
    { element: null, ops: [{ op: "moveSheet", sheet: 0, index: 1 }] },
    { element: one, ops: [{ op: "insertStroke", sheet: 0 }] },
  ];
  assert.deepEqual(coalesced(history, one, new WeakMap()), [
    { ...insert, sheetName: "two", sheetId: 1, otherSheet: true },
  ]);
  assert.equal(coalesced(history, null, new WeakMap()).length, 4);
});

test("a deleted row has no inverse, an inserted one does", () => {
  const insert = { op: "insertRows", sheet: 0, row: 1, count: 2 };
  assert.deepEqual(inverseOf(insert), { ...insert, op: "deleteRows" });
  assert.equal(inverseOf({ ...insert, op: "deleteRows" }), null);
});
