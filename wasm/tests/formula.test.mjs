import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createRequire } from "node:module";
import { before, describe, it } from "node:test";

// `ODR_PAGE_WASM` is set by ctest, empty where the build has no module.
const path = process.env.ODR_PAGE_WASM ?? "";

const num = (number) => ({ type: "number", number });
const str = (text) => ({ type: "string", text });

/// A sheet `Sheet1` of plain values and formulas, keyed `column,row`. Gives
/// what a formula computes in a cell of it.
function sheetOf(module, cells, settings = {}, syntax = "ooxml") {
  const formulas = Object.entries(cells)
    .filter(([, cell]) => cell.formula !== undefined)
    .map(([key, cell]) => {
      const [column, row] = key.split(",").map(Number);
      return { column, row, formula: cell.formula, array: null };
    });
  const source = {
    sheet: (name) => (name.toLowerCase() === "sheet1" ? 0 : null),
    cell: (sheet, column, row) => {
      const cell = cells[`${column},${row}`];
      // a formula holds nothing ahead of the first step of a cycle
      return cell?.type === undefined ? { type: "empty" } : cell;
    },
    extent: () => ({ columns: 4, rows: 4 }),
    name: (name) =>
      ({ total: "SUM(Sheet1!$A$1:$A$3)", relative: "A1" })[
        name.toLowerCase()
      ] ?? null,
  };
  return (formula, column = 3, row = 3, array = null) => {
    const [values] = module.recalculate(
      [{ column, row, formula, array }, ...formulas],
      1,
      syntax,
      0,
      settings,
      source,
    );
    return array === null ? values[0] : values;
  };
}

describe(
  "formulas in the page module",
  { skip: path === "" && "no odr-page.js" },
  () => {
    let module;
    before(async () => {
      module = await createRequire(import.meta.url)(path)();
    });

    const cells = {
      "0,0": num(1),
      "0,1": num(2),
      "0,2": num(3),
      "1,0": str("x"),
      "1,1": { type: "boolean", boolean: true },
      "1,2": { type: "error", text: "#N/A" },
      "2,0": { formula: "A1+A2" },
      "2,1": { formula: "C1*10" },
    };

    it("computes what the cells hold", () => {
      const at = sheetOf(module, cells);
      assert.deepEqual(at("SUM(A1:A3)"), num(6));
      assert.deepEqual(at('IF(B2,"yes","no")'), str("yes"));
      assert.deepEqual(at('B1&"y"'), str("xy"));
      assert.deepEqual(at("Sheet1!A2+1"), num(3));
      assert.deepEqual(at("Total*2"), num(12));
      // a relative name reads from a base cell the formats state apart
      assert.equal(at("Relative"), null);
    });

    it("computes a formula cell it reads", () => {
      assert.deepEqual(sheetOf(module, cells)("C2+1"), num(31));
    });

    it("reads OpenFormula", () => {
      const at = sheetOf(
        module,
        cells,
        { dialect: "libreoffice", nullDate: 0, nullYear: 1930 },
        "opendocument",
      );
      assert.deepEqual(at("of:=SUM([.A1:.A3])"), num(6));
      // a boolean is a number in LibreOffice
      assert.deepEqual(at("of:=[.B2]+1"), num(2));
    });

    it("spells an error as a cell does", () => {
      const at = sheetOf(module, cells);
      assert.deepEqual(at("1/0"), { type: "error", text: "#DIV/0!" });
      assert.deepEqual(at("ISNA(B3)"), { type: "boolean", boolean: true });
    });

    it("computes a chain past what one evaluation nests", () => {
      const chain = { "0,0": num(1) };
      for (let row = 1; row < 200; ++row) {
        chain[`0,${row}`] = { formula: `A${row}+1` };
      }
      assert.deepEqual(sheetOf(module, chain)("A200"), num(200));
    });

    it("fills the range of an array formula", () => {
      const at = sheetOf(module, cells);
      const range = { columns: 2, rows: 2 };
      // the one column repeats
      assert.deepEqual(at("A1:A2+C1", 3, 0, range), [
        num(4),
        num(4),
        num(5),
        num(5),
      ]);
      assert.deepEqual(at("SUM(", 3, 0, range), [null, null, null, null]);
    });

    it("iterates a cycle where the settings say so", () => {
      const cycle = { "0,0": { formula: "B1/2+1" }, "1,0": { formula: "A1" } };
      assert.equal(sheetOf(module, cycle)("A1"), null);
      const iterated = sheetOf(module, cycle, {
        iteration: { steps: 100, difference: 0.001 },
      })("A1");
      assert.ok(Math.abs(iterated.number - 2) < 0.01, iterated.number);
    });

    it("gives no answer where the evaluator has none", () => {
      const at = sheetOf(module, cells);
      assert.equal(at("NOW()"), null);
      assert.equal(at("NOSUCHFUNCTION(1)"), null);
      assert.equal(at("SUM("), null);
      assert.equal(module.recalculate([], 0, "csv", 0, {}, {}), null);
    });

    it("formats a number with a format code", () => {
      assert.equal(module.format(0.256, "0.0%", "en-US", false), "25.6%");
      assert.equal(
        module.format(1234.5, "#,##0.00", "de-DE", false),
        "1.234,50",
      );
      assert.equal(module.format(45000, "yyyy-mm-dd", "", false), "2023-03-15");
      assert.equal(module.format(0, "yyyy-mm-dd", "", true), "1904-01-01");
      assert.equal(module.format(1 / 3, "", "", false), "0.333333333333333");
      assert.equal(module.format(1, '0.0"', "", false), null);
    });

    it("names the category of a format code", () => {
      assert.equal(module.category("0.00%"), "number");
      assert.equal(module.category(""), "number");
      assert.equal(module.category("yyyy-mm-dd"), "date");
      assert.equal(module.category("h:mm"), "time");
      assert.equal(module.category('0.0"'), null);
    });

    it("counts a date as the settings do", () => {
      // 2024-01-01 is 45292 days after 1899-12-30
      assert.equal(module.serial(45292, {}), 45292);
      assert.equal(module.serial(45292, { epoch: 1904 }), 43830);
      assert.equal(module.days(43830, { epoch: 1904 }), 45292);
      assert.equal(
        module.serial(45292, { dialect: "libreoffice", nullDate: 2 }),
        45290,
      );
      // before 1900-03-01 Excel counts one day less, for its 1900-02-29
      assert.equal(module.serial(1, {}), 0);
    });

    it("turns typed input into the syntax of the file and back", () => {
      assert.equal(
        module.toFile("SUM(A1:B2)*2", "opendocument", ""),
        "of:=SUM([.A1:.B2])*2",
      );
      assert.equal(
        module.toFile("Sheet2!$A$1+1", "opendocument", ""),
        "of:=[Sheet2.$A$1]+1",
      );
      assert.equal(module.toFile("SUM(A1:B2)", "ooxml", ""), "SUM(A1:B2)");
      assert.equal(module.toFile("SUM(", "ooxml", ""), null);
      assert.equal(
        module.toInput("of:=SUM([.A1:.B2])*2", "opendocument", ""),
        "SUM(A1:B2)*2",
      );
      assert.equal(module.toInput("of:=SUM(", "opendocument", ""), null);
    });

    it("spells a function name as LibreOffice shows it in a language", () => {
      assert.equal(
        module.toFile("SUMME(A1:B2)*2", "opendocument", "de-DE"),
        "of:=SUM([.A1:.B2])*2",
      );
      assert.equal(module.toFile("summe(A1)", "ooxml", "de-AT"), "SUM(A1)");
      assert.equal(
        module.toFile("ZÄHLENWENN(A1:A3,1)", "ooxml", "de-DE"),
        "COUNTIF(A1:A3,1)",
      );
      assert.equal(
        module.toFile("zählenwenn(A1:A3,1)", "ooxml", "de-DE"),
        "COUNTIF(A1:A3,1)",
      );
      assert.equal(
        module.toFile("сумм(A1:A3)", "ooxml", "ru-RU"),
        "SUM(A1:A3)",
      );
      // an English name and a name in a text stay
      assert.equal(module.toFile("SUM(A1)", "ooxml", "de-DE"), "SUM(A1)");
      assert.equal(
        module.toFile('LEN("SUMME(")', "ooxml", "de-DE"),
        'LEN("SUMME(")',
      );
      assert.equal(
        module.toInput("of:=SUM([.A1:.B2])", "opendocument", "de-DE"),
        "SUMME(A1:B2)",
      );
      assert.equal(
        module.toInput("IF(A1,1,2)", "ooxml", "fr-FR"),
        "SI(A1,1,2)",
      );
      assert.equal(module.toInput("SUM(A1)", "ooxml", "ja-JP"), "SUM(A1)");
    });

    it("states what a formula reads", () => {
      assert.equal(
        module.reads("SUM(A1:B2)+C3", "ooxml", 2, "S"),
        "2,0,1,0,1 2,2,2,2,2",
      );
      assert.equal(module.reads("s!A1", "ooxml", 2, "S"), "2,0,0,0,0");
      assert.equal(module.reads("Other!A1", "ooxml", 2, "S"), "2,0,*,0,*");
      assert.equal(module.reads("SUM(A:A)", "ooxml", 0, "S"), "0,0,0,0,*");
      assert.equal(module.reads("PI()", "ooxml", 0, "S"), "");
      assert.equal(module.reads("NOW()", "ooxml", 0, "S"), "0,0,*,0,*");
      const names = [
        { name: "Total", sheet: null, expression: "S!$B$2:$B$3" },
        { name: "Here", sheet: 1, expression: "S!A1" },
      ];
      assert.equal(
        module.reads("total*2", "ooxml", 0, "S", names),
        "0,1,1,1,2",
      );
      assert.equal(module.reads("Here", "ooxml", 0, "S", names), "0,0,*,0,*");
      assert.equal(
        module.reads("Missing", "ooxml", 0, "S", names),
        "0,0,*,0,*",
      );
    });

    it("moves a formula through a row or column edit", () => {
      const rows = (op, row, count) => ({ op, sheet: 0, row, count });
      assert.equal(
        module.move(
          "of:=[.A1]+[.B2]",
          "opendocument",
          "S",
          rows("insertRows", 1, 2),
          "S",
        ),
        "of:=[.A1]+[.B4]",
      );
      assert.equal(
        module.move("SUM(A1:A3)", "ooxml", "S", rows("deleteRows", 0, 1), "S"),
        "SUM(A1:A2)",
      );
      assert.equal(
        module.move(
          "Other!A5+s!A5",
          "ooxml",
          "S",
          rows("insertRows", 0, 1),
          "S",
        ),
        "Other!A5+s!A6",
      );
      assert.equal(
        module.move("A1*2", "ooxml", "S", rows("deleteRows", 0, 1), "S"),
        "#REF!*2",
      );
      assert.equal(
        module.move(
          "B1+$C$1",
          "ooxml",
          "S",
          { op: "insertColumns", sheet: 0, column: 1, count: 1 },
          "S",
        ),
        "C1+$D$1",
      );
      assert.equal(
        module.move("SUM(", "ooxml", "S", rows("insertRows", 0, 1), "S"),
        null,
      );
      // a name of the whole document: a reference without a sheet stays
      assert.equal(
        module.move("S!$A$2+A2", "ooxml", "S", rows("insertRows", 0, 1), null),
        "S!$A$3+A2",
      );
    });

    it("names the words of a boolean", () => {
      assert.deepEqual(module.booleanWords("fr-FR", "", "FALSCH"), [
        "WAHR",
        "FALSCH",
      ]);
      assert.deepEqual(module.booleanWords("ru-RU", "", ""), [
        "ИСТИНА",
        "ЛОЖЬ",
      ]);
      assert.deepEqual(module.booleanWords("", "", ""), ["TRUE", "FALSE"]);
    });

    it("builds no code at run time", () => {
      const glue = readFileSync(path, "utf8");
      assert.doesNotMatch(glue, /new Function\b/);
      assert.doesNotMatch(glue, /[^\w.$]eval\(/);
    });
  },
);
