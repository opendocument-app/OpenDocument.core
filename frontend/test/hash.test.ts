import assert from "node:assert/strict";
import { test } from "node:test";

import { hashedIndex, withoutHash } from "../src/viewport/hash.ts";

test("a hash names a page by its number, alone or among others", () => {
  assert.equal(hashedIndex("#page=1"), 0);
  assert.equal(hashedIndex("#zoom=2&page=12&x=1"), 11);
  assert.equal(hashedIndex("#page=0"), -1);
});

test("what only looks like a page names none", () => {
  assert.equal(hashedIndex(""), null);
  assert.equal(hashedIndex("#page="), null);
  assert.equal(hashedIndex("#page=2a"), null);
  assert.equal(hashedIndex("#mypage=2"), null);
});

test("a url is the same with another hash", () => {
  assert.equal(withoutHash("about:srcdoc#a#b"), "about:srcdoc");
  assert.equal(withoutHash("file:///a.html"), "file:///a.html");
});
