import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { before, describe, it } from 'node:test';

// `ODR_FORMULA_WASM` is set by ctest, empty where the build has no module.
const path = process.env.ODR_FORMULA_WASM ?? '';

const insert = (offset, text) => ({ op: 'insertText', id: 7, offset, text });

describe('transform in the formula module',
  { skip: path === '' && 'no odr-formula.js' }, () => {
    let transform;
    before(async () => {
      const module = await createRequire(import.meta.url)(path)();
      transform = (ops, applied, appliedFirst) => module.transform(
        JSON.stringify(ops), JSON.stringify(applied), appliedFirst);
    });

    it('moves an insert past one the session ordered first', () => {
      assert.deepEqual(transform([insert(0, 'a')], [insert(0, 'bb')], true),
        { ops: [insert(2, 'a')] });
      assert.deepEqual(transform([insert(0, 'a')], [insert(0, 'bb')], false),
        { ops: [insert(0, 'a')] });
    });

    it('answers a conflict, and keeps working after it', () => {
      const replace = { op: 'setText', id: 7, from: 'x', text: 'y' };
      for (let i = 0; i < 3; ++i) {
        assert.deepEqual(transform([replace], [insert(0, 'b')], true),
          { conflict: 'setText conflicts with insertText applied before' });
      }
      assert.deepEqual(transform([insert(1, 'z')], [insert(0, 'b')], true),
        { ops: [insert(2, 'z')] });
    });

    it('answers null for what is no op array', () => {
      assert.equal(transform({}, [], true), null);
    });
  });
