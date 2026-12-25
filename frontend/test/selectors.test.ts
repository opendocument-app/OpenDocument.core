import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { join } from "node:path";
import { test } from "node:test";

const root = join(import.meta.dirname, "..");
const simple = /^(\*|[\w-]+|[.#:][\w-]+|\[[^\]]*\])$/;

/// What each `:not(...)` in @p text holds.
function negated(text: string): string[] {
  return [...text.matchAll(/:not\(((?:[^()[\]]|\[[^\]]*\])*)/g)].map((m) =>
    m[1].trim(),
  );
}

test("`:not` holds one simple selector, as chromium before 88 needs", () => {
  assert.deepEqual(negated("a:not(x-s:empty),b:not([c])"), [
    "x-s:empty",
    "[c]",
  ]);
  assert.doesNotMatch("x-s:empty", simple);

  const found = ["src", "styles"].flatMap((directory) =>
    readdirSync(join(root, directory), { recursive: true, encoding: "utf8" })
      .filter((name) => /\.(ts|css)$/.test(name))
      .flatMap((name) => {
        const path = join(root, directory, name);
        return negated(readFileSync(path, "utf8"))
          .filter((selector) => !simple.test(selector))
          .map((selector) => `${name}: ${selector}`);
      }),
  );
  assert.deepEqual(found, []);
});
