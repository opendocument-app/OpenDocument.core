import assert from "node:assert/strict";
import { test } from "node:test";

import { defaultTimeout, timeLimit } from "../src/viewport/time-limit.ts";

test("a limit is what the host states, zero too", () => {
  assert.equal(timeLimit({ timeout: 0 }), 0);
  assert.equal(timeLimit({ timeout: 500 }), 500);
});

test("without a usable one it is the default", () => {
  assert.equal(timeLimit(), defaultTimeout);
  assert.equal(timeLimit(null), defaultTimeout);
  assert.equal(timeLimit({ timeout: -1 }), defaultTimeout);
  assert.equal(timeLimit({ timeout: NaN }), defaultTimeout);
});

test("one longer than a timer takes is cut", () => {
  assert.equal(timeLimit({ timeout: Infinity }), 0x7fffffff);
});
