import assert from "node:assert/strict";
import { test } from "node:test";

/// Whether the page's module runs in @p chrome, which its script reads once.
async function runsIn(chrome: number) {
  const script = `../src/editing/module.ts?${chrome}`;
  Object.defineProperty(globalThis, "navigator", {
    configurable: true,
    value: { userAgent: `Chrome/${chrome}.0.1.2 Mobile` },
  });
  Object.assign(globalThis, { window: { createOdrPage() {} } });
  return (await import(script)).runsModule();
}

test("the page's module runs from Chrome 74 on", async () => {
  assert.equal(await runsIn(73), false);
  assert.equal(await runsIn(74), true);
});
