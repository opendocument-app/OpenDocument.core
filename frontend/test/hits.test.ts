import assert from "node:assert/strict";
import { beforeEach, test } from "node:test";

import { Hits } from "../src/search/hits.ts";

Object.assign(globalThis, { Node: { DOCUMENT_POSITION_FOLLOWING: 4 } });

/// A node @p at a place in the document.
function node(at: number) {
  return {
    at,
    compareDocumentPosition(other: { at: number }) {
      return other.at > at ? 4 : 2;
    },
  } as unknown as HTMLElement;
}

function marked(...places: number[]) {
  return places.map((at) => ({ marks: [node(at)] }));
}

const early = node(20);
const late = node(40);
let hits: Hits;

beforeEach(() => {
  hits = new Hits(marked(10, 30));
  hits.select(1);
  hits.merge([
    { chunk: early, count: 3 },
    { chunk: late, count: 2 },
  ]);
});

test("counted hits go between the others, and the selected one stays", () => {
  assert.equal(hits.total, 7);
  assert.equal(hits.current, 4);
  assert.deepEqual(
    hits.entries.map((hit) => hit.chunk),
    [undefined, early, undefined, late],
  );
});

test("a hit counted in a chunk is selected in it once it loads", () => {
  hits.select(3);
  assert.equal(hits.selected?.chunk, early);
  const found = marked(21, 22, 23);
  assert.ok(hits.replace(early, found));
  assert.equal(hits.current, 3);
  assert.equal(hits.selected, found[2]);
});

test("a chunk may hold fewer than were counted, or none", () => {
  hits.select(6);
  assert.ok(hits.replace(late, marked(41)));
  assert.deepEqual([hits.current, hits.total], [5, 6]);
  hits.select(2);
  assert.ok(hits.replace(early, []));
  assert.deepEqual([hits.current, hits.total], [1, 3]);
});

test("a chunk that was not counted goes where it is", () => {
  const found = marked(26);
  assert.ok(hits.replace(node(25), found));
  assert.equal(hits.entries[2], found[0]);
  assert.equal(hits.current, 5);
  assert.ok(!hits.replace(node(27), []));
});
