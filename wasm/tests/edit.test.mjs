// The round trip: render editable, apply the page's diff, save the bytes back.

import assert from "node:assert/strict";
import { after, before, describe, it } from "node:test";

import {
  Document,
  Odr,
  OdrError,
  minimalOds,
  minimalOdt,
  minimalPdf,
} from "./helper.mjs";

// Read out of the html rather than spelled, as the browser does. The runs
// carry the ids an op names; a paragraph carries one too, so the tag counts.
function firstEditableRunId(html) {
  const match = html.match(/<x-s [^>]*data-odr-id="(\d+)"/);
  assert.ok(match, "the editable render carries no run id");
  return Number(match[1]);
}

function firstEditableParagraphId(html) {
  const match = html.match(/<x-p [^>]*data-odr-id="(\d+)"/);
  assert.ok(match, "the editable render carries no paragraph id");
  return Number(match[1]);
}

function firstPageId(html) {
  return Number(html.match(/data-odr-page="(\d+)"/)[1]);
}

describe("edit", () => {
  let odr;
  before(async () => {
    odr = await Odr();
  });
  after(() => odr.closeAll());

  it("edits and renders the same CSV document", () => {
    const doc = odr.open(new TextEncoder().encode("a,b\nc,d\n"), {
      name: "table.csv",
    });
    try {
      assert.equal(doc.isEditable(), true);
      assert.equal(doc.isSavable(), true);
      assert.equal(doc.locale(), null);
      doc.render();
      doc.edit(
        JSON.stringify({
          version: 3,
          ops: [
            {
              op: "setCell",
              sheet: 0,
              column: 0,
              row: 0,
              from: { type: "string", text: "a" },
              value: { type: "string", text: "edited" },
            },
          ],
        }),
      );
      assert.match(doc.render().html, /edited/);
      assert.match(new TextDecoder().decode(doc.save()), /^edited,b/);
    } finally {
      doc.close();
    }
  });

  it("applies the edits that fit and answers the others", () => {
    const doc = odr.open(new TextEncoder().encode("a,b\nc,d\n"), {
      name: "table.csv",
    });
    const write = (column, type) => ({
      op: "setCell",
      sheet: 0,
      column,
      row: 0,
      from: { type: "empty" },
      value: { type, text: "edited" },
    });
    try {
      const refused = doc.editFitting(
        JSON.stringify({
          version: 3,
          ops: [write(0, "picture"), write(1, "string")],
        }),
      );
      assert.equal(refused.length, 1);
      assert.equal(refused[0].index, 0);
      assert.equal(refused[0].op, "setCell");
      assert.ok(refused[0].message);
      assert.match(new TextDecoder().decode(doc.save()), /^a,edited/);
    } finally {
      doc.close();
    }
  });

  it("reports what this document can do", () => {
    const doc = odr.open(minimalOdt());
    try {
      assert.equal(doc.isEditable(), true);
      assert.equal(doc.isSavable(), true);
      assert.equal(doc.isSavable(true), true);
    } finally {
      doc.close();
    }
  });

  it("answers what can be changed in a file", () => {
    const { EditableContent } = odr.enums;
    const text = (content) => new TextEncoder().encode(content);
    for (const [bytes, name, expected] of [
      [minimalOdt(), "a.odt", EditableContent.document],
      [text("a,b\nc,d\n"), "a.csv", EditableContent.document],
      [text("plain"), "a.txt", EditableContent.text],
      [minimalPdf(), "a.pdf", EditableContent.marks],
    ]) {
      const doc = odr.open(bytes, { name });
      try {
        assert.equal(doc.editableContent(), expected, name);
      } finally {
        doc.close();
      }
    }
  });

  it("applies a diff and saves the document it renders", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const { html } = doc.render(0);
      const id = firstEditableRunId(html);
      doc.edit(
        JSON.stringify({
          version: 3,
          ops: [
            { op: "setText", id, from: "hello", text: "edited in the browser" },
          ],
        }),
      );

      // the edit is in the document, so the same service renders it
      assert.match(doc.render(0).html, /edited in the browser/);

      const saved = doc.save();
      assert.ok(saved instanceof Uint8Array);
      // a zip, i.e. the document rather than the rendered page
      assert.deepEqual(Array.from(saved.subarray(0, 2)), [0x50, 0x4b]);

      const reopened = odr.open(saved);
      try {
        assert.equal(reopened.fileType, odr.enums.FileType.odt);
        assert.match(reopened.render(0).html, /edited in the browser/);
      } finally {
        reopened.close();
      }
    } finally {
      doc.close();
    }
  });

  it("writes a sheet cell by position and saves it", () => {
    const doc = odr.open(minimalOds("hello"));
    try {
      doc.edit(
        JSON.stringify({
          version: 3,
          ops: [
            {
              op: "setCell",
              sheet: 0,
              column: 0,
              row: 0,
              from: { type: "empty" },
              value: { type: "number", number: 12.5, text: "12.5" },
            },
          ],
        }),
      );
      assert.match(doc.render(0).html, /12\.5/);

      const reopened = odr.open(doc.save());
      try {
        assert.match(reopened.render(0).html, /12\.5/);
      } finally {
        reopened.close();
      }
    } finally {
      doc.close();
    }
  });

  it("styles a sheet cell by position and saves the style", () => {
    const doc = odr.open(minimalOds("hello"));
    try {
      doc.setCellStyle(0, 0, 0, { fill: "#ffff00", bold: true });
      assert.match(doc.render(0).html, /background-color:#ffff00/);

      const reopened = odr.open(doc.save());
      try {
        const html = reopened.render(0).html;
        assert.match(html, /background-color:#ffff00/);
        assert.match(html, /font-weight:bold/);
      } finally {
        reopened.close();
      }
    } finally {
      doc.close();
    }
  });

  it("answers null for a document stating no locale", () => {
    const doc = odr.open(minimalOds("hello"));
    try {
      assert.equal(doc.locale(), null);
    } finally {
      doc.close();
    }
  });

  it("styles a whole row and a whole column", () => {
    const doc = odr.open(minimalOds("hello"));
    try {
      doc
        .setRowStyle(0, 0, { bold: true })
        .setColumnStyle(0, 3, { fill: "#00ff00" });
      const reopened = odr.open(doc.save());
      try {
        assert.match(reopened.render(0).html, /font-weight:bold/);
      } finally {
        reopened.close();
      }
      assert.throws(() => doc.setRowStyle(0, 0, "bold"), OdrError);
    } finally {
      doc.close();
    }
  });

  it("inserts and deletes rows", () => {
    const doc = odr.open(minimalOds("hello"));
    try {
      doc.insertRows(0, 0, 2);
      const reopened = odr.open(doc.save());
      try {
        assert.match(reopened.render(0).html, /<th[^>]*>3<\/th><td[^>]*>hello/);
      } finally {
        reopened.close();
      }
      doc.deleteRows(0, 0, 2);
      const back = odr.open(doc.save());
      try {
        assert.match(back.render(0).html, /<th[^>]*>1<\/th><td[^>]*>hello/);
      } finally {
        back.close();
      }
    } finally {
      doc.close();
    }
  });

  it("recalculates the stale formulas", () => {
    const doc = odr.open(
      new TextEncoder().encode(
        '<?xml version="1.0" encoding="UTF-8"?>' +
          '<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"' +
          ' xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0"' +
          ' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"' +
          ' office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.spreadsheet">' +
          '<office:body><office:spreadsheet><table:table table:name="s"><table:table-row>' +
          '<table:table-cell office:value-type="float" office:value="1"><text:p>1</text:p></table:table-cell>' +
          '<table:table-cell table:formula="of:=[.A1]*2" office:value-type="float" office:value="2">' +
          "<text:p>2</text:p></table:table-cell>" +
          '<table:table-cell table:formula="of:=[.C1]+1"/>' +
          "</table:table-row></table:table></office:spreadsheet></office:body></office:document>",
      ),
      { editable: true },
    );
    try {
      doc.edit(
        '{"version":3,"ops":[{"op":"setCell","sheet":0,"column":0,"row":0,' +
          '"from":{"type":"empty"},"value":{"type":"number","number":5,"text":"5"}}]}',
      );
      const result = doc.asSpreadsheet().recalculate();
      assert.deepEqual(result.changed, [{ sheet: 0, column: 1, row: 0 }]);
      assert.deepEqual(result.circular, [{ sheet: 0, column: 2, row: 0 }]);
      assert.deepEqual(result.unevaluated, []);
      assert.deepEqual(doc.recalculate().changed, []);
    } finally {
      doc.close();
    }
  });

  it("inserts and deletes columns", () => {
    const doc = odr.open(minimalOds("hello"));
    try {
      doc.insertColumns(0, 0, 2);
      const reopened = odr.open(doc.save());
      try {
        assert.match(
          reopened.render(0).html,
          /<th[^>]*>1<\/th>(<td[^>]*><\/td>){2}<td[^>]*>hello/,
        );
      } finally {
        reopened.close();
      }
      doc.deleteColumns(0, 0, 2);
      const back = odr.open(doc.save());
      try {
        assert.match(back.render(0).html, /<th[^>]*>1<\/th><td[^>]*>hello/);
      } finally {
        back.close();
      }
    } finally {
      doc.close();
    }
  });

  it("refuses a cell style it cannot write", () => {
    const doc = odr.open(minimalOds("hello"));
    try {
      assert.throws(
        () => doc.setCellStyle(0, 0, 0, { highlight: "#ffff00" }),
        OdrError,
      );
      assert.throws(() => doc.setCellStyle(0, 0, 0, "bold"), OdrError);
    } finally {
      doc.close();
    }
  });

  it("edits structurally by id and saves the result", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const id = firstEditableRunId(doc.render(0).html);

      assert.equal(typeof doc.insertTextBefore(id, "before "), "number");
      assert.equal(typeof doc.insertTextAfter(id, " after"), "number");

      const paragraph = doc.insertParagraphAfter(
        Number(doc.render(0).html.match(/<x-p [^>]*data-odr-id="(\d+)"/)[1]),
      );
      doc.appendText(paragraph, "a new paragraph");

      const reopened = odr.open(doc.save());
      try {
        const html = reopened.render(0).html;
        assert.match(html, /before /);
        assert.match(html, /a new paragraph/);
      } finally {
        reopened.close();
      }
    } finally {
      doc.close();
    }
  });

  it("marks a run by id and saves the mark", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const id = firstEditableRunId(doc.render(0).html);
      doc.setTextStyle(id, { bold: true, highlight: "#ffff00" });
      assert.match(doc.render(0).html, /font-weight:bold/);

      const reopened = odr.open(doc.save());
      try {
        const html = reopened.render(0).html;
        assert.match(html, /font-weight:bold/);
        assert.match(html, /background-color:#ffff00/);
      } finally {
        reopened.close();
      }
    } finally {
      doc.close();
    }
  });

  it("refuses a style property it does not know", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const id = firstEditableRunId(doc.render(0).html);
      assert.throws(() => doc.setTextStyle(id, { blink: true }), OdrError);
      assert.throws(() => doc.setTextStyle(id, "bold"), OdrError);
    } finally {
      doc.close();
    }
  });

  it("aligns a paragraph by id and saves the alignment", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const id = firstEditableParagraphId(doc.render(0).html);
      doc.setParagraphStyle(id, { align: "center" });
      assert.match(doc.render(0).html, /text-align:center/);

      const reopened = odr.open(doc.save());
      try {
        assert.match(reopened.render(0).html, /text-align:center/);
      } finally {
        reopened.close();
      }
    } finally {
      doc.close();
    }
  });

  it("indents a first line by id and saves the indent", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const id = firstEditableParagraphId(doc.render(0).html);
      doc.setParagraphStyle(id, { firstLine: "-0.5in" });

      const reopened = odr.open(doc.save());
      try {
        assert.match(reopened.render(0).html, /text-indent:-0\.5in/);
      } finally {
        reopened.close();
      }

      doc.setParagraphStyle(id, { firstLine: null });
      assert.doesNotMatch(doc.render(0).html, /text-indent:-0\.5in/);
    } finally {
      doc.close();
    }
  });

  it("puts a paragraph into a list and out of it", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const id = firstEditableParagraphId(doc.render(0).html);
      assert.equal(doc.paragraphList(id), null);
      doc.setParagraphList(id, { type: "ordered", level: 0 });
      const list = doc.paragraphList(id);
      assert.equal(list.type, "ordered");
      assert.equal(list.level, 0);
      assert.equal(typeof list.style, "string");
      assert.match(doc.render(0).html, /1\./);
      const count = doc.listItemCount(id);
      assert.equal(count.counter.length > 0, true);
      assert.equal(count.level, 0);
      assert.equal(count.format, "decimal");
      assert.equal(count.start, 1);
      const definition = doc.listDefinition(id);
      assert.equal(definition.style, list.style);
      assert.equal(definition.levels[0].format, "decimal");
      assert.throws(
        () => doc.setParagraphList(id, { type: "ordered", level: 2 }),
        OdrError,
      );
      assert.equal(doc.listStart(id), 1);
      doc.setListStart(id, 4);
      assert.equal(doc.listStart(id), 4);
      assert.match(doc.render(0).html, /4\./);
      assert.throws(() => doc.setListStart(id, 0), OdrError);
      doc.setListStart(id, null);
      assert.deepEqual(doc.listLabel(id), { format: "decimal" });
      doc.setListLabel(id, { format: "roman_upper" });
      assert.match(doc.render(0).html, /IV\./);
      assert.throws(() => doc.setListLabel(id, { bullet: "-" }), OdrError);
      doc.setParagraphList(id, null);
      assert.equal(doc.paragraphList(id), null);
      assert.equal(doc.listItemCount(id), null);
      assert.equal(doc.listDefinition(id), null);
    } finally {
      doc.close();
    }
  });

  it("refuses an alignment it does not know", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const id = firstEditableParagraphId(doc.render(0).html);
      assert.throws(
        () => doc.setParagraphStyle(id, { align: "middle" }),
        OdrError,
      );
      assert.throws(() => doc.setParagraphStyle(id, "center"), OdrError);
    } finally {
      doc.close();
    }
  });

  it("removes an element by id", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      doc.removeElement(firstEditableRunId(doc.render(0).html));
      assert.doesNotMatch(doc.render(0).html, /hello/);
    } finally {
      doc.close();
    }
  });

  it("refuses unknown or nonintegral element ids", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const id = firstEditableRunId(doc.render().html);
      for (const invalid of [999999, id + 0.5, -1, NaN, Infinity, 2 ** 64]) {
        assert.throws(() => doc.removeElement(invalid), OdrError);
      }
      assert.match(doc.render().html, /hello/);
    } finally {
      doc.close();
    }
  });

  it("rejects invalid sheet coordinates before an edit", () => {
    const doc = odr.open(minimalOds());
    try {
      for (const invalid of [-1, 0.5, NaN, Infinity, 2 ** 32]) {
        for (const call of [
          () => doc.setCellStyle(0, invalid, 0, { bold: true }),
          () => doc.setRowStyle(0, invalid, { bold: true }),
          () => doc.setColumnStyle(invalid, 0, { bold: true }),
          () => doc.insertRows(0, 0, invalid),
          () => doc.deleteColumns(0, invalid, 1),
        ]) {
          assert.throws(call, OdrError);
        }
      }
      // a comment's author is bold in every view
      assert.doesNotMatch(
        doc.render().html,
        /(?<!odr-annotation-head\{)font-weight:bold/,
      );
    } finally {
      doc.close();
    }
  });

  it("saves without a render having happened", () => {
    const doc = odr.open(minimalOdt("untouched"));
    try {
      assert.match(new TextDecoder().decode(doc.save()), /^PK/);
    } finally {
      doc.close();
    }
  });

  it("edits and saves a plain text file through the same calls", () => {
    const doc = odr.open(new TextEncoder().encode("lorem ipsum"), {
      editable: true,
      name: "notes.txt",
    });
    try {
      assert.equal(doc.isEditable(), true);
      assert.equal(doc.isSavable(), true);
      assert.equal(doc.isSavable(true), false);
      assert.equal(new TextDecoder().decode(doc.save()), "lorem ipsum");

      assert.match(doc.render(0).html, /lorem ipsum/);
      doc.edit(
        JSON.stringify({
          version: 3,
          ops: [
            {
              op: "setContent",
              from: "lorem ipsum",
              text: "edited in the browser",
            },
          ],
        }),
      );
      assert.equal(doc.fileName, "notes.txt");
      assert.match(doc.render(0).html, /edited in the browser/);

      const saved = doc.save();
      assert.equal(new TextDecoder().decode(saved), "edited in the browser");
      const reopened = odr.open(saved);
      try {
        assert.equal(reopened.fileType, odr.enums.FileType.txt);
      } finally {
        reopened.close();
      }

      assert.throws(
        () => doc.save("secret"),
        (error) => {
          assert.equal(error.name, "UnsupportedOperation");
          return true;
        },
      );
    } finally {
      doc.close();
    }
  });

  it("refuses a text file of a type it does not write", () => {
    const doc = odr.open(new TextEncoder().encode('{"a": 1}'), {
      editable: true,
    });
    try {
      assert.equal(doc.isEditable(), false);
      assert.equal(doc.isSavable(), false);
      assert.match(doc.render(0).html, /data-odr-editable="readOnly"/);
      for (const call of [
        () => doc.save(),
        () => doc.edit('{"version":3,"ops":[]}'),
      ]) {
        assert.throws(call, (error) => {
          assert.equal(error.name, "UnsupportedOperation");
          return true;
        });
      }
    } finally {
      doc.close();
    }
  });

  it("refuses a file that is not a document", () => {
    const doc = odr.open(minimalPdf());
    try {
      assert.throws(
        () => doc.save(),
        (error) => {
          assert.ok(error instanceof OdrError);
          assert.equal(error.name, "NoDocumentFile");
          return true;
        },
      );
      assert.throws(() => doc.edit('{"version":3,"ops":[]}'), OdrError);
    } finally {
      doc.close();
    }
  });

  it("saves with a password, which the saved file then asks for", () => {
    const doc = odr.open(minimalOdt());
    try {
      assert.throws(() => doc.save(""), { name: "OdrError" });
      const saved = odr.open(doc.save("secret"));
      try {
        assert.equal(saved.isPasswordEncrypted(), true);
        assert.throws(
          () => saved.decrypt("wrong"),
          (error) => {
            assert.equal(error.name, "WrongPassword");
            return true;
          },
        );
        saved.decrypt("secret");
        assert.match(saved.render().html, /hello/);

        // saved without one, it would lose its password
        assert.equal(saved.isSavable(), false);
        assert.equal(saved.isSavable(true), true);

        const clear = odr.open(saved.removePassword().save());
        try {
          assert.equal(clear.isPasswordEncrypted(), false);
          assert.match(clear.render().html, /hello/);
        } finally {
          clear.close();
        }
      } finally {
        saved.close();
      }
    } finally {
      doc.close();
    }
  });

  it("creates a document of every type that states create", () => {
    for (const { fileType, capabilities } of odr.fileTypes()) {
      if (!capabilities.create) {
        continue;
      }
      const doc = odr.create(fileType);
      try {
        assert.equal(doc.fileType, fileType);
        assert.equal(doc.isEditable(), true);
      } finally {
        doc.close();
      }
    }
  });

  it("refuses to create a type that cannot be created", () => {
    assert.throws(
      () => odr.create(odr.enums.FileType.doc),
      (error) => {
        assert.ok(error instanceof OdrError);
        assert.equal(error.name, "UnsupportedFileType");
        return true;
      },
    );
  });

  it("hands out a handle only for its document type", () => {
    const doc = odr.create(odr.enums.FileType.odt);
    try {
      assert.ok(doc.asTextDocument() instanceof Document);
      for (const as of ["asSpreadsheet", "asPresentation", "asDrawing"]) {
        assert.throws(() => doc[as](), { name: "WrongDocumentType" });
      }
      assert.equal(doc.insertSheet, undefined);
      assert.deepEqual(doc.recalculate().changed, []);
    } finally {
      doc.close();
    }
  });

  it("puts a text box on a drawing page", () => {
    const doc = odr
      .open(
        new TextEncoder().encode(
          '<?xml version="1.0" encoding="UTF-8"?>' +
            '<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"' +
            ' xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"' +
            ' office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.graphics">' +
            '<office:body><office:drawing><draw:page draw:name="p"/>' +
            "</office:drawing></office:body></office:document>",
        ),
        { editable: true },
      )
      .asDrawing();
    try {
      const page = Number(doc.render(0).html.match(/data-odr-page="(\d+)"/)[1]);
      const box = doc.insertTextBox(page, {
        x: "2cm",
        y: "2cm",
        width: "8cm",
        height: "2cm",
      });
      doc.appendText(box.paragraph, "drawn");
      const reopened = odr.open(doc.save(), { name: "drawn.fodg" });
      try {
        assert.match(reopened.render(0).html, /drawn/);
      } finally {
        reopened.close();
      }
    } finally {
      doc.close();
    }
  });

  for (const [type, as, target] of [
    ["odt", "asTextDocument", firstEditableParagraphId],
    ["docx", "asTextDocument", firstEditableParagraphId],
    ["ods", "asSpreadsheet", () => 0],
    ["xlsx", "asSpreadsheet", () => 0],
    ["odp", "asPresentation", firstPageId],
    ["pptx", "asPresentation", firstPageId],
    ["odg", "asDrawing", firstPageId],
  ]) {
    it(`draws a stroke in a new ${type}`, () => {
      const doc = odr
        .create(odr.enums.FileType[type], { editable: true })
        [as]();
      try {
        const at = target(doc.render(0).html);
        const points = [72, 72, 144, 90];
        const stroke = { points, color: "#ff0000", width: "2pt" };
        const id = doc.insertStroke(at, stroke);
        assert.throws(
          () => doc.insertStroke(at, { ...stroke, points: [72] }),
          OdrError,
        );
        assert.throws(
          () => doc.insertStroke(at, { ...stroke, points: undefined }),
          OdrError,
        );
        assert.throws(
          () => doc.insertStroke(at, { ...stroke, color: "red" }),
          OdrError,
        );

        const reopened = odr.open(doc.save());
        try {
          assert.match(reopened.render(0).html, /stroke[:=]"?#ff0000/i);
        } finally {
          reopened.close();
        }
        doc.removeElement(id);
        assert.doesNotMatch(doc.render(0).html, /stroke[:=]"?#ff0000/i);
      } finally {
        doc.close();
      }
    });
  }

  it("inserts a sheet and lists it as a view", () => {
    const doc = odr.create(odr.enums.FileType.xlsx).asSpreadsheet();
    try {
      const sheets = () =>
        doc
          .listViews()
          .map((view) => view.name)
          .filter((name) => /^(Front|Sheet\d)$/.test(name));
      assert.deepEqual(sheets(), ["Sheet1"]);
      doc.insertSheet(0, "Front").insertSheet(2);
      assert.deepEqual(sheets(), ["Front", "Sheet1", "Sheet3"]);
      assert.throws(() => doc.insertSheet(0, "front"), OdrError);
    } finally {
      doc.close();
    }
  });

  for (const type of ["odp", "pptx"]) {
    it(`saves a slide and a text box inserted into ${type}`, () => {
      const doc = odr.create(odr.enums.FileType[type]).asPresentation();
      try {
        const layouts = doc.slideLayouts();
        assert.deepEqual(
          layouts.map((layout) => layout.name),
          [
            "Title Slide",
            "Title and Content",
            "Section Header",
            "Two Content",
            "Title Only",
            "Blank",
          ],
        );
        assert.equal(layouts[1].placeholders.length, 2);
        assert.match(layouts[1].placeholders[0].width, /^[\d.]+(cm|in)$/);

        const views = doc.listViews().length;
        const slide = doc.insertSlide(1, 1);
        assert.equal(slide.frames.length, 2);
        assert.equal(slide.paragraphs.length, 2);
        assert.equal(doc.listViews().length, views + 1);
        doc.appendText(slide.paragraphs[0], "Agenda");

        const box = doc.insertTextBox(slide.id, {
          x: "2cm",
          y: "12cm",
          width: "10cm",
          height: "1.5cm",
        });
        doc.appendText(box.paragraph, "note");
        assert.throws(
          () =>
            doc.insertTextBox(slide.id, {
              x: "2cm",
              y: "12cm",
              width: "0cm",
              height: "1cm",
            }),
          OdrError,
        );
        assert.throws(() => doc.insertSlide(9, 0), OdrError);

        const reopened = odr.open(doc.save());
        try {
          const html = reopened.render(0).html;
          assert.match(html, /Agenda/);
          assert.match(html, /note/);
        } finally {
          reopened.close();
        }
      } finally {
        doc.close();
      }
    });
  }

  it("moves and removes sheets and lists them as views", () => {
    const doc = odr.create(odr.enums.FileType.xlsx).asSpreadsheet();
    try {
      const sheets = () =>
        doc
          .listViews()
          .map((view) => view.name)
          .filter((name) => /^(B|C|Sheet\d)$/.test(name));
      doc.insertSheet(1, "B").insertSheet(2, "C");
      doc.moveSheet(2, 0);
      assert.deepEqual(sheets(), ["C", "Sheet1", "B"]);
      doc.removeSheet(1);
      assert.deepEqual(sheets(), ["C", "B"]);
      assert.throws(() => doc.moveSheet(0, 2), OdrError);
      doc.removeSheet(0);
      assert.throws(() => doc.removeSheet(0), OdrError);
    } finally {
      doc.close();
    }
  });

  for (const type of ["odp", "pptx"]) {
    it(`moves and removes slides of ${type} and lists them as views`, () => {
      const doc = odr.create(odr.enums.FileType[type]).asPresentation();
      try {
        const views = doc.listViews().length;
        const blank = doc.insertSlide(1, 5);
        const content = doc.insertSlide(2, 4);
        doc.appendText(content.paragraphs[0], "kept");
        doc.moveSlide(blank.id, 0);
        doc.removeElement(blank.id);
        assert.equal(doc.listViews().length, views + 1);
        assert.throws(() => doc.moveSlide(content.id, 2), OdrError);

        const reopened = odr.open(doc.save());
        try {
          assert.match(reopened.render(0).html, /kept/);
        } finally {
          reopened.close();
        }
      } finally {
        doc.close();
      }
    });
  }

  it("lists a slide an envelope inserted as a view", () => {
    const doc = odr.create(odr.enums.FileType.odp);
    try {
      const views = doc.listViews().length;
      doc.edit(
        JSON.stringify({
          version: 3,
          ops: [{ op: "insertSlide", index: 1, layout: 5, id: "0:1" }],
        }),
      );
      assert.equal(doc.listViews().length, views + 1);
    } finally {
      doc.close();
    }
  });

  it("types into a created document and saves it", () => {
    const doc = odr.create(odr.enums.FileType.odt, { editable: true });
    try {
      const id = firstEditableParagraphId(doc.render(0).html);
      doc.edit(
        JSON.stringify({
          version: 3,
          ops: [
            {
              op: "insertRun",
              parent: id,
              text: "typed in the browser",
              id: "0:1",
            },
          ],
        }),
      );

      const reopened = odr.open(doc.save());
      try {
        assert.match(reopened.render(0).html, /typed in the browser/);
      } finally {
        reopened.close();
      }
    } finally {
      doc.close();
    }
  });

  it("applies the transactions of a connected page, counting them", () => {
    const doc = odr.open(minimalOdt("hello"), { editable: true });
    try {
      const id = firstEditableRunId(doc.render(0).html);
      assert.equal(doc.editRevision(), 0);
      const typed = doc.applyTransaction({
        version: 3,
        client: 1,
        id: 1,
        base: 0,
        ops: [{ op: "insertRun", after: id, text: "!", id: "1:1" }],
      });
      assert.equal(typed.revision, 1);
      assert.equal(typeof typed.ids["1:1"], "number");
      assert.deepEqual(typed.inverse, [
        { op: "removeElement", id: typed.ids["1:1"] },
      ]);
      assert.equal(typed.ops.length, 1);

      // a later transaction names what an earlier one created
      doc.applyTransaction(
        JSON.stringify({
          version: 3,
          ops: [{ op: "insertText", id: "1:1", offset: 1, text: "?" }],
        }),
      );
      assert.match(doc.render(0).html, />!\?</);

      assert.throws(
        () =>
          doc.applyTransaction({
            version: 3,
            ops: [{ op: "deleteText", id, offset: 0, text: "x" }],
          }),
        OdrError,
      );
      assert.equal(doc.editRevision(), 2);
    } finally {
      doc.close();
    }
  });
});
