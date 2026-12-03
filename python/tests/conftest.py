import zipfile

import pytest

ODT_CONTENT_XML = """<?xml version="1.0" encoding="UTF-8"?>
<office:document-content
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"
    xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
    office:version="1.2">
  <office:automatic-styles>
    <text:list-style style:name="Bullets">
      <text:list-level-style-bullet text:level="1" text:bullet-char="•"/>
    </text:list-style>
    <text:list-style style:name="Numbers">
      <text:list-level-style-number text:level="1" style:num-format="1"
          style:num-suffix="."/>
    </text:list-style>
  </office:automatic-styles>
  <office:body>
    <office:text>
      <text:p>Hello from pyodr!</text:p>
      <text:p>Second paragraph</text:p>
      <text:list text:style-name="Bullets">
        <text:list-item><text:p>Bulleted</text:p></text:list-item>
      </text:list>
      <text:list text:style-name="Numbers">
        <text:list-item><text:p>First</text:p></text:list-item>
        <text:list-item><text:p>Second</text:p></text:list-item>
      </text:list>
    </office:text>
  </office:body>
</office:document-content>
"""

ODT_STYLES_XML = """<?xml version="1.0" encoding="UTF-8"?>
<office:document-styles
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    office:version="1.2">
  <office:styles/>
  <office:automatic-styles/>
  <office:master-styles/>
</office:document-styles>
"""

ODT_MANIFEST_XML = """<?xml version="1.0" encoding="UTF-8"?>
<manifest:manifest
    xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0"
    manifest:version="1.2">
  <manifest:file-entry manifest:full-path="/"
      manifest:media-type="application/vnd.oasis.opendocument.text"/>
  <manifest:file-entry manifest:full-path="content.xml"
      manifest:media-type="text/xml"/>
  <manifest:file-entry manifest:full-path="styles.xml"
      manifest:media-type="text/xml"/>
</manifest:manifest>
"""


ODT_OUTLINE_CONTENT_XML = """<?xml version="1.0" encoding="UTF-8"?>
<office:document-content
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
    office:version="1.2">
  <office:body>
    <office:text>
      <text:h text:outline-level="1">Chapter</text:h>
      <text:h text:outline-level="2">Section</text:h>
      <text:p>Body</text:p>
    </office:text>
  </office:body>
</office:document-content>
"""

ODT_OUTLINE_STYLES_XML = """<?xml version="1.0" encoding="UTF-8"?>
<office:document-styles
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"
    xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
    office:version="1.2">
  <office:styles>
    <text:outline-style style:name="Outline">
      <text:outline-level-style text:level="1" style:num-format="1"/>
      <text:outline-level-style text:level="2" style:num-format="1"
          text:display-levels="2"/>
    </text:outline-style>
  </office:styles>
  <office:automatic-styles/>
  <office:master-styles/>
</office:document-styles>
"""


ODS_CONTENT_XML = """<?xml version="1.0" encoding="UTF-8"?>
<office:document-content
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0"
    xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
    office:version="1.2">
  <office:body>
    <office:spreadsheet>
      <table:table table:name="s">
        <table:table-row>
          <table:table-cell office:value-type="string">
            <text:p>cell</text:p>
          </table:table-cell>
        </table:table-row>
      </table:table>
    </office:spreadsheet>
  </office:body>
</office:document-content>
"""


@pytest.fixture
def ods_path(tmp_path):
    """A minimal OpenDocument spreadsheet of one cell, built from inline XML."""
    path = tmp_path / "minimal.ods"
    with zipfile.ZipFile(path, "w") as archive:
        archive.writestr(
            "mimetype",
            "application/vnd.oasis.opendocument.spreadsheet",
            compress_type=zipfile.ZIP_STORED,
        )
        archive.writestr("content.xml", ODS_CONTENT_XML)
        archive.writestr("styles.xml", ODT_STYLES_XML)
        archive.writestr(
            "META-INF/manifest.xml",
            ODT_MANIFEST_XML.replace("opendocument.text", "opendocument.spreadsheet"),
        )
    return path


@pytest.fixture
def odt_path(tmp_path):
    """A minimal OpenDocument text file built from inline XML."""
    path = tmp_path / "minimal.odt"
    with zipfile.ZipFile(path, "w") as archive:
        archive.writestr(
            "mimetype",
            "application/vnd.oasis.opendocument.text",
            compress_type=zipfile.ZIP_STORED,
        )
        archive.writestr("content.xml", ODT_CONTENT_XML)
        archive.writestr("styles.xml", ODT_STYLES_XML)
        archive.writestr("META-INF/manifest.xml", ODT_MANIFEST_XML)
    return path


@pytest.fixture
def outline_odt_path(tmp_path):
    """An OpenDocument text whose two headings are numbered by its outline."""
    path = tmp_path / "outline.odt"
    with zipfile.ZipFile(path, "w") as archive:
        archive.writestr(
            "mimetype",
            "application/vnd.oasis.opendocument.text",
            compress_type=zipfile.ZIP_STORED,
        )
        archive.writestr("content.xml", ODT_OUTLINE_CONTENT_XML)
        archive.writestr("styles.xml", ODT_OUTLINE_STYLES_XML)
        archive.writestr("META-INF/manifest.xml", ODT_MANIFEST_XML)
    return path


def _pdf(objects) -> bytes:
    """A pdf of `objects`, offsets computed so the cross-reference table is right.

    An object given as a `(dictionary entries, data)` pair is a stream.
    """
    out = bytearray(b"%PDF-1.7\n")
    offsets = []
    for index, body in enumerate(objects):
        if isinstance(body, tuple):
            entries, data = body
            body = (
                b"<< %s /Length %d >>\nstream\n" % (entries, len(data))
                + data
                + b"\nendstream"
            )
        offsets.append(len(out))
        out += b"%d 0 obj\n" % (index + 1) + body + b"\nendobj\n"
    start = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objects) + 1)
    for offset in offsets:
        out += b"%010d 00000 n \n" % offset
    out += b"trailer\n<< /Size %d /Root 1 0 R >>\n" % (len(objects) + 1)
    out += b"startxref\n%d\n%%%%EOF\n" % start
    return bytes(out)


def _mini_pdf() -> bytes:
    """A one-page pdf."""
    return _pdf(
        [
            b"<< /Type /Catalog /Pages 2 0 R >>",
            b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
            b"/Resources << >> /Contents 4 0 R >>",
            b"<< /Length 5 >>\nstream\nBT ET\nendstream",
        ]
    )


def two_page_pdf() -> bytes:
    """Two pages under one inheriting `Pages`; the first paints a line, a curve,
    a run of text and an image, and carries two annotations. The same file as
    `two_pages()` in `test/src/pdf_document_test.cpp`."""
    return _pdf(
        [
            b"<< /Type /Catalog /Pages 2 0 R >>",
            b"<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 "
            b"/MediaBox [0 0 200 300] >>",
            b"<< /Type /Page /Parent 2 0 R /CropBox [190 290 10 10] "
            b"/Rotate 90 /Resources << /Font << /F1 5 0 R >> "
            b"/XObject << /Im1 7 0 R >> >> /Contents 6 0 R "
            b"/Annots [8 0 R << /Type /Annot /Subtype /Link "
            b"/Rect [0 0 1 1] /Contents <FEFF00E4> >>] >>",
            b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] "
            b"/Resources << >> >>",
            b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
            (
                b"",
                b"q 1 0 0 RG 2 w 1 J 10 10 m 50 50 l S Q\n"
                b"q 0 0 1 rg 10 10 m 20 30 30 30 40 10 c f Q\n"
                b"BT /F1 12 Tf 20 30 Td (Hello) Tj ET\n"
                b"q 10 0 0 10 60 60 cm /Im1 Do Q\n",
            ),
            (
                b"/Type /XObject /Subtype /Image /Width 1 /Height 1 "
                b"/ColorSpace /DeviceRGB /BitsPerComponent 8",
                b"\xff\x00\x00",
            ),
            b"<< /Type /Annot /Subtype /Highlight /Rect [100 50 10 20] "
            b"/Contents (Note) /C [1 0 0] >>",
        ]
    )


@pytest.fixture
def pdf_path(tmp_path):
    path = tmp_path / "minimal.pdf"
    path.write_bytes(_mini_pdf())
    return path


@pytest.fixture
def csv_path(tmp_path):
    path = tmp_path / "table.csv"
    path.write_text("name,value\nalpha,1\nbeta,2\n")
    return path


@pytest.fixture
def txt_path(tmp_path):
    path = tmp_path / "note.txt"
    path.write_text("hello text file\nsecond line\n")
    return path


@pytest.fixture
def json_path(tmp_path):
    path = tmp_path / "data.json"
    path.write_text('{\n  "name": "pyodr",\n  "values": [1, 2, 3]\n}\n')
    return path


@pytest.fixture
def two_page_pdf_path(tmp_path):
    path = tmp_path / "two-pages.pdf"
    path.write_bytes(two_page_pdf())
    return path
