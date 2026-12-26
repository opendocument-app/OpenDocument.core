// The round trip the browser drives: mark a pdf up, get the bytes back.

import assert from "node:assert/strict";
import { after, before, describe, it } from "node:test";

import { Odr, OdrError, minimalPdf } from "./helper.mjs";

const highlight = JSON.stringify({
  version: 1,
  annotations: [
    {
      page: 0,
      type: "highlight",
      quads: [[72, 700, 300, 700, 72, 688, 300, 688]],
      color: [1, 0.9, 0.2],
    },
  ],
});

describe("annotate", () => {
  let odr;
  before(async () => {
    odr = await Odr();
  });
  after(() => odr.closeAll());

  it("appends the annotation to the source", () => {
    const source = minimalPdf();
    const doc = odr.open(source);
    try {
      assert.equal(doc.capabilities().annotate, true);
      const result = doc.annotate(highlight);

      assert.ok(result.length > source.length);
      // the source is copied through and the annotation written after it
      assert.deepEqual(result.slice(0, source.length), source);

      const text = Buffer.from(result).toString("latin1");
      assert.match(text, /\/Highlight/);
      assert.match(text, /\/Subtype \/Form/);
    } finally {
      doc.close();
    }
  });

  it("refuses a payload it does not understand", () => {
    const doc = odr.open(minimalPdf());
    try {
      assert.throws(() => doc.annotate('{"version": 4}'), OdrError);
      assert.throws(() => doc.annotate("not json"), OdrError);
    } finally {
      doc.close();
    }
  });

  it("takes pages of another pdf", () => {
    const doc = odr.open(minimalPdf());
    const other = odr.open(minimalPdf());
    try {
      const payload = JSON.stringify({
        version: 3,
        pages: [{ page: 0 }, { source: "a", page: 0 }],
      });
      for (const result of [
        doc.annotate(payload, { a: other }),
        doc.exportPages(payload, { a: other }),
      ]) {
        const copy = odr.open(result);
        try {
          assert.equal(copy.pdfDocument().pageCount(), 2);
        } finally {
          copy.close();
        }
      }
      assert.throws(() => doc.annotate(payload), OdrError);
    } finally {
      other.close();
      doc.close();
    }
  });

  it("writes pages as a new file", () => {
    const doc = odr.open(minimalPdf());
    try {
      const pages = (list) => JSON.stringify({ version: 2, pages: list });
      const result = doc.exportPages(pages([{ page: 0 }, { page: 0 }]));
      const copy = odr.open(result);
      try {
        assert.equal(copy.pdfDocument().pageCount(), 2);
      } finally {
        copy.close();
      }
      assert.throws(() => doc.exportPages(pages([{ page: 9 }])), OdrError);
    } finally {
      doc.close();
    }
  });
});
