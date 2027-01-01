import assert from "node:assert/strict";
import { test } from "node:test";

import type { Op } from "../src/odr.ts";
import type { CellBox } from "../src/sheet-editor/ranges.ts";
import {
  boxesOf,
  markDependents,
  markLinked,
  movedFormulaCells,
} from "../src/sheet-editor/formula-cells.ts";
import type {
  FormulaCell,
  WrittenFormula,
} from "../src/sheet-editor/formula-cells.ts";

/// A formula in column B that reads @p reads.
function formulaCell(cell: string, row: number, ...reads: CellBox[]) {
  const result: FormulaCell<string> = {
    cell,
    formula: cell,
    moves: [],
    array: null,
    at: { column: 1, row },
    reads,
    elsewhere: [],
  };
  return result;
}

const none = new WeakMap<Op, WrittenFormula<string>>();

test("the stated reads are told by the sheet they are on", () => {
  assert.deepEqual(boxesOf("0,1,2,3,4 1,0,0,0,0 0,0,0,0,*", 0), {
    reads: [
      [1, 2, 3, 4],
      [0, 0, 0, Infinity],
    ],
    elsewhere: [{ sheet: 1, box: [0, 0, 0, 0] }],
  });
  assert.deepEqual(boxesOf("", 0), { reads: [], elsewhere: [] });
});

test("a write marks the formulas that read it, and theirs", () => {
  const cells = [
    formulaCell("sum", 0, [0, 0, 0, 3]),
    formulaCell("of sum", 1, [1, 1, 0, 0]),
    formulaCell("other", 2, [0, 0, 9, 9]),
  ];
  const entries = movedFormulaCells(
    cells,
    [{ op: "setCell", column: 0, row: 2 }],
    none,
    0,
  );
  assert.deepEqual(
    entries.map((entry) => entry.marked),
    [true, false, false],
  );
  markDependents(entries);
  assert.deepEqual(
    entries.map((entry) => entry.marked),
    [true, true, false],
  );
});

test("a write takes the formula of its cell, and brings its own", () => {
  const op: Op = {
    op: "setCell",
    column: 1,
    row: 0,
    value: { type: "formula", formula: "A5" },
  };
  const written = new WeakMap([[op, { cell: "old", reads: "0,0,0,4,4" }]]);
  const cells = [formulaCell("old", 0, [0, 0, 0, 0])];
  const entries = movedFormulaCells(cells, [op], written, 0);
  assert.equal(entries.length, 1);
  assert.equal(entries[0].formula, "A5");
  assert.deepEqual(entries[0].reads, [[0, 0, 4, 4]]);
  assert.equal(entries[0].marked, true);
});

test("a row op moves a formula and its reads, and leaves the page's", () => {
  const cells = [
    formulaCell("gone", 0, [0, 0, 5, 5]),
    formulaCell("kept", 4, [0, 0, 0, 0], [0, 0, 0, 5]),
  ];
  const op = { op: "deleteRows", row: 0, count: 1 };
  const entries = movedFormulaCells(cells, [op], none, 0);
  assert.deepEqual(
    entries.map((entry) => entry.cell),
    ["kept"],
  );
  assert.deepEqual(entries[0].at, { column: 1, row: 3 });
  assert.deepEqual(entries[0].reads, [[0, 0, 0, 4]]);
  assert.deepEqual(entries[0].moves, [op]);
  assert.deepEqual(cells[1].at, { column: 1, row: 4 });
  assert.deepEqual(cells[1].moves, []);
});

test("a row op of another sheet moves the formula's text alone", () => {
  const op = { op: "deleteRows", row: 0, count: 1, otherSheet: true };
  const [entry] = movedFormulaCells(
    [formulaCell("a", 0, [0, 0, 0, 0])],
    [op],
    none,
    0,
  );
  assert.deepEqual(entry.at, { column: 1, row: 0 });
  assert.deepEqual(entry.reads, [[0, 0, 0, 0]]);
  assert.deepEqual(entry.moves, [op]);
  assert.equal(entry.marked, true);
});

test("a row op of another sheet moves what is read there", () => {
  const cells = [
    {
      ...formulaCell("a", 0),
      elsewhere: [
        { sheet: 1, box: [0, 0, 5, 5] as CellBox },
        { sheet: 1, box: [0, 0, 0, 0] as CellBox },
        { sheet: 2, box: [0, 0, 5, 5] as CellBox },
      ],
    },
  ];
  const op = {
    op: "deleteRows",
    row: 0,
    count: 1,
    otherSheet: true,
    sheetId: 1,
  };
  const [entry] = movedFormulaCells(cells, [op], none, 0);
  assert.deepEqual(entry.elsewhere, [
    { sheet: 1, box: [0, 0, 4, 4] },
    { sheet: 2, box: [0, 0, 5, 5] },
  ]);
});

test("a write reaches formulas across sheets, and back", () => {
  const away = (cell: string, row: number, sheet: number, box: CellBox) => ({
    ...formulaCell(cell, row),
    elsewhere: [{ sheet, box }],
  });
  const sheets = [
    {
      id: 0,
      cells: [
        away("of 1", 0, 1, [0, 0, 0, 9]),
        formulaCell("beside", 1, [1, 1, 0, 0]),
        away("loop", 2, 1, [1, 1, 0, 0]),
        away("apart", 3, 1, [0, 0, 20, 20]),
      ],
    },
    { id: 1, cells: [away("of beside", 0, 0, [1, 1, 1, 1])] },
  ].map(({ id, cells }) => ({
    id,
    written: id === 1 ? [{ column: 0, row: 3 }] : [],
    entries: movedFormulaCells<string>(cells, [], none, id),
  }));
  markLinked(sheets);
  assert.deepEqual(
    sheets.map((sheet) => sheet.entries.map((entry) => entry.marked)),
    [[true, true, true, false], [true]],
  );
});
