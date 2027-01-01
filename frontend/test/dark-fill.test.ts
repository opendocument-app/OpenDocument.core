import assert from "node:assert/strict";
import { test } from "node:test";

import { darkFill } from "../src/sheet-editor/dark-fill.ts";

test("a dark fill is the one `html::dark_fill` computes", () => {
  const fills = {
    "#ffffff": "#161b22",
    "#000000": "#636363",
    "#dce6f2": "#142130",
    "#ffff00": "#1d1f00",
    "#ff0000": "#680004",
    "#0000ff": "#0027ae",
  };
  Object.entries(fills).forEach(([fill, dark]) => {
    assert.equal(darkFill(fill), dark);
  });
});
