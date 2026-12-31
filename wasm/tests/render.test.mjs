import assert from "node:assert/strict";
import { after, before, describe, it } from "node:test";

import {
  Odr,
  OdrError,
  fixture,
  minimalOds,
  minimalOdt,
  minimalPdf,
} from "./helper.mjs";

describe("render", () => {
  let odr;
  before(async () => {
    odr = await Odr();
  });
  after(() => odr.closeAll());

  it("rejects invalid numeric config and view indices", () => {
    const bytes = minimalOdt();
    for (const invalid of [-1, 0.5, NaN, Infinity, 2 ** 64]) {
      for (const config of [
        { pageRangeBegin: invalid },
        { pageRangeEnd: invalid },
        { viewportWidth: invalid },
        { spreadsheetStyleBuffer: invalid },
        { spreadsheetCellLimit: invalid },
        { spreadsheetLimit: { rows: invalid, columns: 1 } },
        { spreadsheetLimit: { rows: 1, columns: invalid } },
      ]) {
        assert.throws(() => odr.open(bytes, config), OdrError);
      }
    }
    const doc = odr.open(bytes);
    try {
      for (const invalid of [-1, 0.5, NaN, Infinity, 2 ** 32]) {
        assert.throws(() => doc.render(invalid), OdrError);
      }
      assert.match(doc.render(0).html, /hello/);
    } finally {
      doc.close();
    }
  });

  it("renders with another config and keeps the edits", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const id = Number(
        doc.render(0).html.match(/<x-s [^>]*data-odr-id="(\d+)"/)[1],
      );
      doc.edit(
        JSON.stringify({
          version: 3,
          ops: [{ op: "setText", id, from: "hello", text: "edited" }],
        }),
      );

      const { html } = doc.configure({ editable: false }).render(0);
      assert.match(html, /edited/);
      assert.doesNotMatch(html, /<x-s [^>]*data-odr-id/);

      assert.throws(() => doc.configure({ pageRangeBegin: -1 }), OdrError);
      assert.doesNotMatch(doc.render(0).html, /<x-s [^>]*data-odr-id/);
      assert.match(
        doc.configure({ editable: true }).render(0).html,
        /<x-s [^>]*data-odr-id/,
      );
    } finally {
      doc.close();
    }
  });

  it("passes pagination options to the rendered view", () => {
    const doc = odr.open(minimalOdt(), {
      textDocumentPagination: true,
      textDocumentPageBreaks: false,
      textDocumentPageBorders: false,
      textDocumentPageAnimation: false,
      textScale: 1.25,
    });
    try {
      const { html } = doc.render(0);
      assert.match(html, /data-odr-pagination="true"/);
      assert.match(html, /data-odr-page-breaks="false"/);
      assert.match(html, /data-odr-page-borders="false"/);
      assert.match(html, /data-odr-page-animation="false"/);
      assert.match(html, /--odr-text-scale:1\.25/);
    } finally {
      doc.close();
    }
  });

  it("renders a view to self-contained html", () => {
    const doc = odr.open(fixture("mixed-layout.odt"));
    try {
      const views = doc.listViews();
      assert.equal(views.length, 1);
      const { pageSize, ...view } = views[0];
      // A4
      assert.ok(Math.abs(pageSize.width - 595.3) < 1, pageSize.width);
      assert.ok(Math.abs(pageSize.height - 841.9) < 1, pageSize.height);
      assert.deepEqual(view, {
        name: "document",
        index: 0,
        path: "document.html",
        kind: odr.enums.HtmlViewKind.document,
      });

      const { html, externalResources } = doc.render(0);
      assert.match(html, /^<!DOCTYPE html>/);
      assert.match(html, /<style>/);
      assert.match(html, /window\.odr|var odr/);

      // The point of the default config: nothing to fetch, so the html can go
      // straight into a `blob:` iframe.
      assert.deepEqual(externalResources, []);
      for (const [, src] of html.matchAll(/<img[^>]+src="([^"]*)"/g)) {
        assert.ok(
          src.startsWith("data:"),
          `image src is not inline, so a blob: iframe would 404 on it: ${src}`,
        );
      }
    } finally {
      doc.close();
    }
  });

  it("renders bytes built in memory, with no file involved", () => {
    const doc = odr.open(minimalOdt("hello from a buffer"));
    try {
      assert.match(doc.render(0).html, /hello from a buffer/);
    } finally {
      doc.close();
    }
  });

  it("reads a view back through the virtual filesystem", () => {
    const doc = odr.open(fixture("mixed-layout.odt"));
    try {
      const rendered = doc.render(0).html;
      const { bytes, mimeType } = doc.read("document.html");

      assert.equal(mimeType, "text/html");
      assert.ok(bytes instanceof Uint8Array);
      assert.equal(Buffer.from(bytes).toString("utf8"), rendered);
    } finally {
      doc.close();
    }
  });

  it("reports an unknown path rather than returning empty bytes", () => {
    const doc = odr.open(fixture("mixed-layout.odt"));
    try {
      assert.throws(
        () => doc.read("nope.html"),
        (e) => {
          assert.ok(e instanceof OdrError);
          assert.equal(e.name, "FileNotFound");
          return true;
        },
      );
    } finally {
      doc.close();
    }
  });

  // The C++ suite covers where the floor lands; this only proves the sides
  // cross the binding as css lengths, omitted ones staying omitted.
  it("honours a minimum content margin", () => {
    const plain = odr.open(fixture("mixed-layout.odt"));
    const inset = odr.open(fixture("mixed-layout.odt"), {
      minContentMargin: { top: "12px", left: "1cm" },
    });
    try {
      assert.ok(
        !plain.render(0).html.includes(".odr-document{--odr-min-margin"),
      );
      const html = inset.render(0).html;
      assert.ok(
        html.includes(
          ".odr-document{--odr-min-margin-top:12px;--odr-min-margin-left:1cm;}",
        ),
      );
      assert.ok(!html.includes("--odr-min-margin-right:"));
    } finally {
      plain.close();
      inset.close();
    }
  });

  it("honours a config passed at open", () => {
    const plain = odr.open(fixture("mixed-layout.odt"));
    const editable = odr.open(fixture("mixed-layout.odt"), { editable: true });
    try {
      // `editable` writes the address the mode needs; the mode writes the
      // `contenteditable`.
      assert.doesNotMatch(
        plain.render(0).html,
        /<x-[^>]*\sdata-odr-id="[^"]+"/,
      );
      assert.match(editable.render(0).html, /<x-[^>]*\sdata-odr-id="[^"]+"/);
    } finally {
      plain.close();
      editable.close();
    }
  });

  it("takes fonts from the sources a host orders", () => {
    const doc = odr.open(fixture("mixed-layout.odt"), {
      fontSources: [
        {
          type: "faces",
          faces: [
            {
              family: "Brand",
              url: "https://example.com/b.woff2",
              weight: "bold",
              style: "italic",
            },
          ],
        },
        { type: "system" },
      ],
    });
    try {
      assert.ok(
        doc
          .render(0)
          .html.includes(
            "@font-face{font-family:'Brand';font-weight:bold;font-style:italic;" +
              "src:url('https://example.com/b.woff2')",
          ),
      );
    } finally {
      doc.close();
    }
  });

  it("honours a frame prompt", () => {
    const plain = odr.open(fixture("mixed-layout.odt"), { editable: true });
    const worded = odr.open(fixture("mixed-layout.odt"), {
      editable: true,
      editingFramePrompt: "Tippen",
    });
    try {
      assert.doesNotMatch(plain.render(0).html, /data-odr-frame-prompt="/);
      assert.match(worded.render(0).html, /data-odr-frame-prompt="Tippen"/);
    } finally {
      plain.close();
      worded.close();
    }
  });

  it("honours a page layout", () => {
    const column = odr.open(minimalOds());
    const single = odr.open(minimalOds(), {
      pageLayout: odr.enums.HtmlPageLayout.single,
    });
    try {
      // the attribute, not the name: the page script names it too
      assert.ok(
        !column.render(0).html.includes('data-odr-page-layout="single"'),
      );
      assert.ok(
        single.render(0).html.includes('data-odr-page-layout="single"'),
      );
    } finally {
      column.close();
      single.close();
    }
  });

  it("runs the pages edge to edge without page borders", () => {
    const framed = odr.open(minimalPdf());
    const borderless = odr.open(minimalPdf(), { pageBorders: false });
    try {
      assert.ok(
        !framed
          .render(0)
          .html.includes(".odr-document.odr-document .odr-page{"),
      );
      assert.ok(
        borderless
          .render(0)
          .html.includes(".odr-document.odr-document .odr-page{"),
      );
    } finally {
      framed.close();
      borderless.close();
    }
  });

  it("draws the grid past the content unless asked not to", () => {
    const grid = odr.open(minimalOds());
    const plain = odr.open(minimalOds(), { spreadsheetGrid: false });
    try {
      // the attribute, not the name: the page script names it too
      assert.ok(grid.render(0).html.includes('data-odr-sheet-max="'));
      assert.ok(!plain.render(0).html.includes('data-odr-sheet-max="'));
    } finally {
      grid.close();
      plain.close();
    }
  });

  it("carries the page module where a sheet edits", () => {
    const withFormula = new TextEncoder().encode(
      '<?xml version="1.0" encoding="UTF-8"?>' +
        '<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"' +
        ' xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0"' +
        ' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"' +
        ' office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.spreadsheet">' +
        '<office:body><office:spreadsheet><table:table table:name="s"><table:table-row>' +
        '<table:table-cell office:value-type="float" office:value="1"><text:p>1</text:p></table:table-cell>' +
        '<table:table-cell table:formula="of:=[.A1]*2" office:value-type="float" office:value="2">' +
        "<text:p>2</text:p></table:table-cell>" +
        "</table:table-row></table:table></office:spreadsheet></office:body></office:document>",
    );
    const carries = (bytes, editable) => {
      const doc = odr.open(bytes, { editable });
      try {
        // the module's definition, not a script that names the factory;
        // babel writes it without spaces
        return /var createOdrPage ?=/.test(doc.render(0).html);
      } finally {
        doc.close();
      }
    };
    assert.equal(carries(withFormula, true), true);
    // the page opens a formula on what the module turns it into
    const doc = odr.open(withFormula, { editable: true });
    try {
      assert.doesNotMatch(doc.render(0).html, /data-odr-lock="formula"/);
    } finally {
      doc.close();
    }
    assert.equal(carries(withFormula, false), false);
    // a formula can be typed into a sheet that holds none
    assert.equal(carries(minimalOds(), true), true);
  });
});
