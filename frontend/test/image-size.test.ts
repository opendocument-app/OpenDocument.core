import assert from "node:assert/strict";
import { test } from "node:test";

import { imageSize } from "../src/document-editor/image-size.ts";

const base64 = (...bytes: number[]) => btoa(String.fromCharCode(...bytes));

test("a picture file states its size", () => {
  const png = [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a];
  const header = [0, 0, 0, 13, 0x49, 0x48, 0x44, 0x52, 0, 0, 1, 44, 0, 0, 0, 7];
  assert.deepEqual(imageSize(base64(...png, ...header), "image/png"), {
    width: 300,
    height: 7,
  });
  const gif = [0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 44, 1, 7, 0];
  assert.deepEqual(imageSize(base64(...gif), "image/gif"), {
    width: 300,
    height: 7,
  });
  // a segment and a Huffman table come before the frame
  const segments = [0xff, 0xe0, 0, 4, 0, 0, 0xff, 0xc4, 0, 3, 0];
  const frame = [0xff, 0xc2, 0, 11, 8, 0, 7, 1, 44];
  assert.deepEqual(
    imageSize(base64(0xff, 0xd8, ...segments, ...frame), "image/jpeg"),
    { width: 300, height: 7 },
  );
});

test("what is no such file states none", () => {
  assert.equal(imageSize(base64(0xff, 0xd8), "image/jpeg"), null);
  assert.equal(
    imageSize(base64(0xff, 0xd8, 0xff, 0xe0, 0, 0), "image/jpeg"),
    null,
  );
  assert.equal(imageSize(base64(1, 2, 3), "image/png"), null);
  assert.equal(imageSize("not base64", "image/gif"), null);
  assert.equal(imageSize("", "image/gif"), null);
});
