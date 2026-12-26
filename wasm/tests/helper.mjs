// Test plumbing. Inputs are built in memory wherever the assertion allows it,
// following `python/AGENTS.md`; `testfixtures/` holds only the two that cannot
// be — a document with real layout, and an encrypted one.

import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { deflateRawSync } from "node:zlib";

const here = dirname(fileURLToPath(import.meta.url));

// `ODR_WASM_DIST` is set by ctest; the fallback is where a by-hand cmake build
// puts it.
export const dist = process.env.ODR_WASM_DIST ?? join(here, "..", "..", "dist");

// A static `export ... from` needs a literal specifier, and the package's
// location is only known at run time, so the module is loaded once up front.
const pkg = await import(`${dist}/index.js`);

export const { OdrError, Document, PdfPageEdit } = pkg;

export async function Odr() {
  return pkg.Odr.load();
}

export function fixture(name) {
  return new Uint8Array(readFileSync(join(here, "..", "testfixtures", name)));
}

const crcTable = (() => {
  const table = new Int32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let k = 0; k < 8; k++) {
      c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    }
    table[i] = c;
  }
  return table;
})();

function crc32(buffer) {
  let c = -1;
  for (const byte of buffer) {
    c = crcTable[(c ^ byte) & 0xff] ^ (c >>> 8);
  }
  return (c ^ -1) >>> 0;
}

// Built by hand, so the tests carry no packaging dependency. `store: true`
// writes an entry uncompressed, which ODF requires of `mimetype`.
function zip(entries) {
  const locals = [];
  const centrals = [];
  let offset = 0;

  for (const { name, data, store = false } of entries) {
    const raw = Buffer.from(data);
    const body = store ? raw : deflateRawSync(raw);
    const nameBytes = Buffer.from(name, "utf8");
    const method = store ? 0 : 8;

    const local = Buffer.alloc(30 + nameBytes.length);
    local.writeUInt32LE(0x04034b50, 0);
    local.writeUInt16LE(20, 4);
    local.writeUInt16LE(method, 8);
    local.writeUInt32LE(crc32(raw), 14);
    local.writeUInt32LE(body.length, 18);
    local.writeUInt32LE(raw.length, 22);
    local.writeUInt16LE(nameBytes.length, 26);
    nameBytes.copy(local, 30);
    locals.push(local, body);

    const central = Buffer.alloc(46 + nameBytes.length);
    central.writeUInt32LE(0x02014b50, 0);
    central.writeUInt16LE(20, 4);
    central.writeUInt16LE(20, 6);
    central.writeUInt16LE(method, 10);
    central.writeUInt32LE(crc32(raw), 16);
    central.writeUInt32LE(body.length, 20);
    central.writeUInt32LE(raw.length, 24);
    central.writeUInt16LE(nameBytes.length, 28);
    central.writeUInt32LE(offset, 42);
    nameBytes.copy(central, 46);
    centrals.push(central);

    offset += local.length + body.length;
  }

  const directory = Buffer.concat(centrals);
  const end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0);
  end.writeUInt16LE(entries.length, 8);
  end.writeUInt16LE(entries.length, 10);
  end.writeUInt32LE(directory.length, 12);
  end.writeUInt32LE(offset, 16);

  return new Uint8Array(Buffer.concat([...locals, directory, end]));
}

// `mimetype` uncompressed and a manifest naming the one part, which is what
// the documents below share.
function odf(mimetype, content) {
  return zip([
    { name: "mimetype", data: mimetype, store: true },
    {
      name: "META-INF/manifest.xml",
      data:
        '<?xml version="1.0" encoding="UTF-8"?>' +
        '<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.2">' +
        `<manifest:file-entry manifest:full-path="/" manifest:media-type="${mimetype}"/>` +
        '<manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>' +
        "</manifest:manifest>",
    },
    {
      name: "content.xml",
      data: `<?xml version="1.0" encoding="UTF-8"?>${content}`,
    },
  ]);
}

// The smallest odt that renders: one paragraph carrying `text`.
export function minimalOdt(text = "hello") {
  return odf(
    "application/vnd.oasis.opendocument.text",
    "<office:document-content" +
      ' xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"' +
      ' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"' +
      ' office:version="1.2">' +
      "<office:body><office:text>" +
      `<text:p>${text}</text:p>` +
      "</office:text></office:body></office:document-content>",
  );
}

// The smallest ods that renders: one sheet, one string cell holding `text`.
export function minimalOds(text = "hello") {
  return odf(
    "application/vnd.oasis.opendocument.spreadsheet",
    "<office:document-content" +
      ' xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"' +
      ' xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0"' +
      ' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"' +
      ' office:version="1.2">' +
      "<office:body><office:spreadsheet>" +
      '<table:table table:name="Sheet1"><table:table-row>' +
      '<table:table-cell office:value-type="string">' +
      `<text:p>${text}</text:p>` +
      "</table:table-cell></table:table-row></table:table>" +
      "</office:spreadsheet></office:body></office:document-content>",
  );
}

// The smallest pdf that opens: one page, its cross-reference offsets computed.
export function minimalPdf() {
  return pdf([
    "<< /Type /Catalog /Pages 2 0 R >>",
    "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
    "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792]" +
      " /Resources << >> /Contents 4 0 R >>",
    "<< /Length 5 >>\nstream\nBT ET\nendstream",
  ]);
}

// Two pages under one inheriting `Pages`; the first paints a line, a curve, a
// run of text and an image, and carries two annotations. The same file as
// `two_pages()` in `test/src/pdf_document_test.cpp`.
export function twoPagePdf() {
  return pdf([
    "<< /Type /Catalog /Pages 2 0 R >>",
    "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 /MediaBox [0 0 200 300] >>",
    "<< /Type /Page /Parent 2 0 R /CropBox [190 290 10 10] /Rotate 90" +
      " /Resources << /Font << /F1 5 0 R >> /XObject << /Im1 7 0 R >> >>" +
      " /Contents 6 0 R /Annots [8 0 R << /Type /Annot /Subtype /Link" +
      " /Rect [0 0 1 1] /Contents <FEFF00E4> >>] >>",
    "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources << >> >>",
    "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
    stream(
      "",
      "q 1 0 0 RG 2 w 1 J 10 10 m 50 50 l S Q\n" +
        "q 0 0 1 rg 10 10 m 20 30 30 30 40 10 c f Q\n" +
        "BT /F1 12 Tf 20 30 Td (Hello) Tj ET\n" +
        "q 10 0 0 10 60 60 cm /Im1 Do Q\n",
    ),
    stream(
      "/Type /XObject /Subtype /Image /Width 1 /Height 1" +
        " /ColorSpace /DeviceRGB /BitsPerComponent 8",
      "\xff\x00\x00",
    ),
    "<< /Type /Annot /Subtype /Highlight /Rect [100 50 10 20]" +
      " /Contents (Note) /C [1 0 0] >>",
  ]);
}

// A stream object; each character of `data` is one byte.
function stream(entries, data) {
  return `<< ${entries} /Length ${data.length} >>\nstream\n${data}\nendstream`;
}

// A pdf of `objects`, its cross-reference offsets computed so they are right.
// Every character is one latin-1 byte.
function pdf(objects) {
  let out = "%PDF-1.7\n";
  const offsets = [];
  objects.forEach((body, index) => {
    offsets.push(out.length);
    out += `${index + 1} 0 obj\n${body}\nendobj\n`;
  });

  const start = out.length;
  out += `xref\n0 ${objects.length + 1}\n0000000000 65535 f \n`;
  for (const offset of offsets) {
    out += `${String(offset).padStart(10, "0")} 00000 n \n`;
  }
  out += `trailer\n<< /Size ${objects.length + 1} /Root 1 0 R >>\n`;
  out += `startxref\n${start}\n%%EOF\n`;

  return new Uint8Array(Buffer.from(out, "latin1"));
}
