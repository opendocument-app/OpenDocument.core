// The read-only view of a pdf, on the same file as the C++ suite.

import assert from "node:assert/strict";
import { after, before, describe, it } from "node:test";

import { Odr, OdrError, PdfPageEdit, twoPagePdf } from "./helper.mjs";

describe("pdf document", () => {
  let odr;
  let enums;
  let doc;
  let pdf;
  before(async () => {
    odr = await Odr();
    enums = odr.enums;
    doc = odr.open(twoPagePdf());
    pdf = doc.pdfDocument();
  });
  after(() => odr.closeAll());

  it("reads the page tree", () => {
    assert.equal(pdf.pageCount(), 2);
    const first = pdf.page(0);
    assert.equal(first.index(), 0);
    assert.deepEqual(first.reference(), { id: 3, generation: 0 });
    assert.deepEqual(first.mediaBox(), { x1: 0, y1: 0, x2: 200, y2: 300 });
    assert.deepEqual(first.cropBox(), { x1: 10, y1: 10, x2: 190, y2: 290 });
    assert.equal(first.rotation(), 90);

    const second = pdf.pages()[1];
    assert.deepEqual(second.cropBox(), second.mediaBox());
    assert.deepEqual(second.annotations(), []);
    assert.deepEqual(second.content(), []);

    assert.ok(first.equals(pdf.page(0)));
    assert.ok(!first.equals(second));
    assert.throws(() => pdf.page(2), OdrError);
  });

  it("reads objects", () => {
    const root = pdf.trailer().value.Root;
    assert.equal(root.type, enums.PdfObjectType.reference);
    assert.deepEqual(root.value, { id: 1, generation: 0 });

    const catalog = pdf.catalog();
    assert.equal(catalog.type, enums.PdfObjectType.dictionary);
    assert.deepEqual(Object.keys(catalog.value).sort(), ["Pages", "Type"]);
    assert.equal(Object.getPrototypeOf(catalog.value), null);

    const pages = pdf.object(catalog.value.Pages.value);
    assert.deepEqual(pages.value.Count, {
      type: enums.PdfObjectType.integer,
      value: 2,
    });
    assert.equal(pages.value.Kids.value.length, 2);
    assert.deepEqual(pages.value.Kids.value[1].value, { id: 4, generation: 0 });

    const font = pdf.object({ id: 5 });
    assert.deepEqual(font.value.BaseFont, {
      type: enums.PdfObjectType.name,
      value: "Helvetica",
    });

    assert.equal(pdf.object({ id: 99 }).type, enums.PdfObjectType.null);
    const contents = pdf.object({ id: 8 }).value.Contents;
    assert.equal(contents.type, enums.PdfObjectType.string);
    assert.equal(Buffer.from(contents.value).toString("latin1"), "Note");
  });

  it("reads annotations", () => {
    const [highlight, link] = pdf.page(0).annotations();

    assert.deepEqual(highlight.reference(), { id: 8, generation: 0 });
    assert.equal(highlight.subtype(), "Highlight");
    assert.deepEqual(highlight.rect(), { x1: 10, y1: 20, x2: 100, y2: 50 });
    assert.equal(highlight.contents(), "Note");
    assert.deepEqual(highlight.color(), {
      red: 255,
      green: 0,
      blue: 0,
      alpha: 255,
    });
    assert.deepEqual(highlight.content(), []);
    assert.equal(highlight.object().value.Subtype.value, "Highlight");

    assert.equal(link.reference(), null);
    assert.equal(link.subtype(), "Link");
    assert.equal(link.contents(), "ä");
    assert.equal(link.color(), null);
  });

  it("reads fonts and images", () => {
    const page = pdf.page(0);

    const [font, ...otherFonts] = page.fonts();
    assert.equal(otherFonts.length, 0);
    assert.deepEqual(font, {
      reference: { id: 5, generation: 0 },
      subtype: "Type1",
      name: "Helvetica",
      isEmbedded: false,
    });

    const [image, ...otherImages] = page.images();
    assert.equal(otherImages.length, 0);
    assert.deepEqual(image.reference, { id: 7, generation: 0 });
    assert.equal(image.width, 1);
    assert.equal(image.height, 1);
    assert.equal(image.mimeType, "image/png");
    assert.ok(image.data instanceof Uint8Array);
    assert.equal(image.data[0], 0x89);
  });

  it("reads page content", () => {
    const page = pdf.page(0);
    const [line, curve, text, draw, ...rest] = page.content();
    assert.equal(rest.length, 0);

    assert.equal(line.kind, "path");
    assert.ok(line.stroke && !line.fill);
    assert.deepEqual(line.strokeColor, {
      red: 255,
      green: 0,
      blue: 0,
      alpha: 255,
    });
    assert.equal(line.lineWidth, 2);
    assert.equal(line.lineCap, enums.PdfLineCap.round);
    assert.equal(line.subpaths.length, 1);
    assert.deepEqual(line.subpaths[0].start, { x: 10, y: 10 });
    assert.equal(
      line.subpaths[0].segments[0].type,
      enums.PdfPathSegmentType.line,
    );
    assert.deepEqual(line.subpaths[0].segments[0].end, { x: 50, y: 50 });

    assert.equal(curve.kind, "path");
    assert.ok(curve.fill && !curve.hasFillPattern);
    assert.deepEqual(curve.fillColor, {
      red: 0,
      green: 0,
      blue: 255,
      alpha: 255,
    });
    const cubic = curve.subpaths[0].segments[0];
    assert.equal(cubic.type, enums.PdfPathSegmentType.cubic);
    assert.deepEqual(cubic.control1, { x: 20, y: 30 });

    assert.equal(text.kind, "text");
    assert.equal(text.text, "Hello");
    assert.equal(text.size, 12);
    assert.equal(text.transform.e, 20);
    assert.equal(text.transform.f, 30);
    assert.ok(text.width > 0);
    assert.equal(text.renderingMode, enums.PdfTextRenderingMode.fill);
    assert.deepEqual(text.font, page.fonts()[0]);

    assert.equal(draw.kind, "image");
    assert.deepEqual(draw.transform, {
      a: 10,
      b: 0,
      c: 0,
      d: 10,
      e: 60,
      f: 60,
    });
    assert.deepEqual(draw.image, page.images()[0]);
    assert.deepEqual(draw.data, page.images()[0].data);
  });

  it("refuses what is no page of this Odr", async () => {
    assert.throws(() => PdfPageEdit.of(undefined), TypeError);
    const foreign = (await Odr()).open(twoPagePdf());
    const edit = PdfPageEdit.of(foreign.pdfDocument().page(0));
    assert.throws(() => odr.writePdf([edit]), TypeError);
    foreign.close();
  });

  it("writes pages of several documents", () => {
    const other = odr.open(twoPagePdf());
    const turned = PdfPageEdit.of(pdf.page(0)).rotated(90);
    assert.ok(turned.page().equals(pdf.page(0)));
    assert.equal(PdfPageEdit.blank().page(), null);
    try {
      const written = odr.open(
        odr.writePdf([
          PdfPageEdit.of(other.pdfDocument().page(1)),
          PdfPageEdit.blank(),
          turned,
        ]),
      );
      assert.equal(written.pdfDocument().pageCount(), 3);
      assert.equal(written.pdfDocument().page(2).rotation(), 180);
      written.close();
    } finally {
      other.close();
    }
    assert.throws(() => odr.writePdf([PdfPageEdit.blank()]), OdrError);
    assert.throws(() => odr.writePdf([turned.rotated(45)]), OdrError);
  });

  it("crosses structured cloning", () => {
    const page = pdf.page(0);
    const cloned = structuredClone({
      content: page.content(),
      object: page.object(),
      annotations: page.annotations().map((annotation) => annotation.rect()),
    });
    assert.equal(cloned.content[2].text, "Hello");
    assert.equal(cloned.object.value.Rotate.value, 90);
  });

  it("refuses another file", () => {
    const text = odr.open(new TextEncoder().encode("plain"), { name: "a.txt" });
    try {
      assert.throws(() => text.pdfDocument(), OdrError);
    } finally {
      text.close();
    }
  });
});
