import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { before, describe, it } from "node:test";

// `ODR_PAGE_WASM` is set by ctest, empty where the build has no module.
const path = process.env.ODR_PAGE_WASM ?? "";

const insert = (offset, text) => ({ op: "insertText", id: 7, offset, text });

describe(
  "transform in the page module",
  { skip: path === "" && "no odr-page.js" },
  () => {
    let module;
    let transform;
    before(async () => {
      module = await createRequire(import.meta.url)(path)();
      transform = (ops, applied, appliedFirst) =>
        module.transform(
          JSON.stringify(ops),
          JSON.stringify(applied),
          appliedFirst,
        );
    });

    it("moves an insert past one the session ordered first", () => {
      assert.deepEqual(transform([insert(0, "a")], [insert(0, "bb")], true), {
        ops: [insert(2, "a")],
      });
      assert.deepEqual(transform([insert(0, "a")], [insert(0, "bb")], false), {
        ops: [insert(0, "a")],
      });
    });

    it("answers a conflict, and keeps working after it", () => {
      const replace = { op: "setText", id: 7, from: "x", text: "y" };
      for (let i = 0; i < 3; ++i) {
        assert.deepEqual(transform([replace], [insert(0, "b")], true), {
          conflict: "setText conflicts with insertText applied before",
        });
      }
      assert.deepEqual(transform([insert(1, "z")], [insert(0, "b")], true), {
        ops: [insert(2, "z")],
      });
    });

    it("answers null for what is no op array", () => {
      assert.equal(transform({}, [], true), null);
    });

    it("moves a position past ops", () => {
      const at = { element: 7, offset: 1 };
      const moved = (ops, movesWithInsert) =>
        module.transformPosition(
          JSON.stringify(at),
          JSON.stringify(ops),
          movesWithInsert,
        );
      assert.deepEqual(moved([insert(1, "ab")], false), at);
      assert.deepEqual(moved([insert(1, "ab")], true), {
        element: 7,
        offset: 3,
      });
      assert.equal(moved([{ op: "removeElement", id: 7 }], false), null);
    });
  },
);
