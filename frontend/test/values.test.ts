import assert from "node:assert/strict";
import { test } from "node:test";

import { dragged } from "../src/document-editor/frame-geometry.ts";
import {
  centimetres,
  hexOver,
  luminance,
  pixels,
  storable,
} from "../src/document-editor/values.ts";
import { automaticOn, hexOf } from "../src/colors.ts";

test("a transparent colour is none", () => {
  assert.equal(hexOf("rgb(1, 2, 255)"), "#0102ff");
  assert.equal(hexOf("rgba(1, 2, 3, 0.5)"), "#010203");
  assert.equal(hexOf("rgba(0, 0, 0, 0)"), null);
  assert.equal(hexOf("red"), null);
});

test("automatic text is white on a dark fill", () => {
  assert.equal(automaticOn("#1f3864"), "#ffffff");
  assert.equal(automaticOn("#ffff00"), "initial");
});

test("a translucent colour is mixed with what is under it", () => {
  assert.equal(hexOver("rgba(0, 0, 0, 0)", "#1e1e1e"), null);
  assert.equal(hexOver("rgb(1, 2, 3)", "#1e1e1e"), "#010203");
  assert.equal(hexOver("rgba(0, 0, 0, 0.05)", "#ffffff"), "#f2f2f2");
  assert.equal(hexOver("rgba(255, 255, 255, 0.1)", "#1e1e1e"), "#353535");
});

test("white is lightest, and green lighter than blue", () => {
  assert.equal(luminance("#000000"), 0);
  assert.equal(Math.round(luminance("#ffffff") * 1000), 1000);
  assert.ok(luminance("#00ff00") > luminance("#0000ff"));
});

test("a fixed length goes to pixels and back, no other does", () => {
  assert.equal(pixels("1in", 0), 96);
  assert.equal(pixels("-3pt", 0), -4);
  assert.equal(pixels("50%", 7), 7);
  assert.equal(pixels("auto", 7), 7);
  assert.equal(centimetres(96), "2.54cm");
});

test("a character XML cannot hold goes, a pair of surrogates stays", () => {
  assert.equal(storable("a\fb\0c\u{d83d}d\u{fffe}"), "a bcd");
  assert.equal(storable("\t\n\r\u{1f600}"), "\t\n\r\u{1f600}");
});

const start = { left: 100, top: 50, width: 40, height: 30 };

test("the far edges stay where a frame is dragged as small as it gets", () => {
  assert.deepEqual(dragged(start, "nw", 100, 100), {
    left: 132,
    top: 72,
    width: 8,
    height: 8,
  });
  assert.deepEqual(dragged(start, "se", -100, -100), {
    left: 100,
    top: 50,
    width: 8,
    height: 8,
  });
});

test("an edge moves its own side alone, a move the whole frame", () => {
  assert.deepEqual(dragged(start, "e", 5, 5), { ...start, width: 45 });
  assert.deepEqual(dragged(start, "move", 5, -5), {
    ...start,
    left: 105,
    top: 45,
  });
});
