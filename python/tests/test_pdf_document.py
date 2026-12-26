import pytest

import pyodr


@pytest.fixture
def document(two_page_pdf_path):
    return pyodr.open(str(two_page_pdf_path)).as_pdf_file().document()


def test_reads_the_page_tree(document):
    assert document.page_count() == 2
    first = document.page(0)
    assert first.index() == 0
    assert first.reference() == pyodr.PdfObjectReference(3, 0)
    box = first.media_box()
    assert (box.x1, box.y1, box.x2, box.y2) == (0, 0, 200, 300)
    crop = first.crop_box()
    assert (crop.x1, crop.y1, crop.x2, crop.y2) == (10, 10, 190, 290)
    assert crop.width() == 180
    assert first.rotation() == 90

    second = document.pages()[1]
    assert second.crop_box() == second.media_box()
    assert second.annotations() == []
    assert second.content() == []

    assert document.page(0) == first
    assert first != second
    with pytest.raises(IndexError):
        document.page(2)


def test_reads_objects(document):
    root = document.trailer().get("Root")
    assert root.type() == pyodr.PdfObjectType.reference
    assert root.as_reference() == pyodr.PdfObjectReference(1, 0)
    assert str(root.as_reference()) == "1 0 R"

    catalog = document.catalog()
    assert catalog.keys() == ["Pages", "Type"]
    assert catalog.get("Missing").is_null()

    pages = catalog.get("Pages").resolve()
    assert pages.get("Count").as_integer() == 2
    assert pages.get("Kids").size() == 2
    assert pages.get("Kids").at(1).as_reference() == pyodr.PdfObjectReference(4, 0)
    with pytest.raises(IndexError):
        pages.get("Kids").at(2)

    font = document.object(pyodr.PdfObjectReference(5, 0))
    assert font.get("BaseFont").as_name() == "Helvetica"
    with pytest.raises(pyodr.ValueNotStatedError):
        font.get("BaseFont").as_string()

    assert document.object(pyodr.PdfObjectReference(99)).is_null()
    assert document.object(pyodr.PdfObjectReference(8)).get("Contents").as_string() == (
        b"Note"
    )


def test_reads_annotations(document):
    highlight, link = document.page(0).annotations()

    assert highlight.reference() == pyodr.PdfObjectReference(8, 0)
    assert highlight.subtype() == "Highlight"
    rect = highlight.rect()
    assert (rect.x1, rect.y1, rect.x2, rect.y2) == (10, 20, 100, 50)
    assert highlight.contents() == "Note"
    assert highlight.color().rgb() == 0xFF0000
    assert highlight.content() == []
    assert highlight.object().get("Subtype").as_name() == "Highlight"

    assert link.reference() is None
    assert link.subtype() == "Link"
    assert link.contents() == "ä"
    assert link.color() is None


def test_reads_fonts_and_images(document):
    page = document.page(0)

    (font,) = page.fonts()
    assert font.reference() == pyodr.PdfObjectReference(5, 0)
    assert font.subtype() == "Type1"
    assert font.name() == "Helvetica"
    assert not font.is_embedded()

    (image,) = page.images()
    assert image.reference() == pyodr.PdfObjectReference(7, 0)
    assert (image.width(), image.height()) == (1, 1)
    assert image.mime_type() == "image/png"
    assert image.data().startswith(b"\x89PNG")
    assert image.object().get("Subtype").as_name() == "Image"


def test_reads_page_content(document):
    page = document.page(0)
    line, curve, text, draw = page.content()

    assert isinstance(line, pyodr.PdfPath)
    assert line.stroke() and not line.fill()
    assert line.stroke_color().rgb() == 0xFF0000
    assert line.line_width() == 2
    assert line.line_cap() == pyodr.PdfLineCap.round
    (subpath,) = line.subpaths()
    assert (subpath.start.x, subpath.start.y) == (10, 10)
    (segment,) = subpath.segments
    assert segment.type == pyodr.PdfPathSegmentType.line
    assert (segment.end.x, segment.end.y) == (50, 50)

    assert curve.fill() and not curve.has_fill_pattern()
    assert curve.fill_color().rgb() == 0x0000FF
    cubic = curve.subpaths()[0].segments[0]
    assert cubic.type == pyodr.PdfPathSegmentType.cubic
    assert (cubic.control1.x, cubic.control1.y) == (20, 30)

    assert isinstance(text, pyodr.PdfText)
    assert text.text() == "Hello"
    assert text.size() == 12
    assert (text.transform().e, text.transform().f) == (20, 30)
    assert text.width() > 0
    assert text.rendering_mode() == pyodr.PdfTextRenderingMode.fill
    assert text.font() == page.fonts()[0]

    assert isinstance(draw, pyodr.PdfImageDraw)
    transform = draw.transform()
    assert (transform.a, transform.d, transform.e, transform.f) == (10, 10, 60, 60)
    assert draw.image() == page.images()[0]
    assert draw.data() == page.images()[0].data()


def test_reads_a_name_that_is_no_utf8(two_page_pdf_path):
    data = two_page_pdf_path.read_bytes()
    two_page_pdf_path.write_bytes(data.replace(b"/Helvetica", b"/#CB#CE#CC"))
    document = pyodr.open(str(two_page_pdf_path)).as_pdf_file().document()

    (font,) = document.page(0).fonts()
    assert font.name() == "\ufffd\ufffd\ufffd"
    assert font.object().get("BaseFont").as_name() == font.name()


def test_handles_outlive_the_file_and_document(two_page_pdf_path):
    def first_page_annotations():
        file = pyodr.open(str(two_page_pdf_path)).as_pdf_file()
        return file.document().page(0).annotations()

    annotations = first_page_annotations()
    assert annotations[0].contents() == "Note"


def test_writes_pages_of_several_documents(document, pdf_path):
    other = pyodr.open(str(pdf_path)).as_pdf_file().document()
    turned = pyodr.PdfPageEdit.of(document.page(0)).rotated(90)
    assert turned.page() == document.page(0)
    assert turned.rotation() == 90
    blank = pyodr.PdfPageEdit.blank()
    assert blank.page() is None

    result = pyodr.write_pdf([pyodr.PdfPageEdit.of(other.page(0)), blank, turned])
    pages = pyodr.open(pyodr.File.from_memory(result)).as_pdf_file().document().pages()
    assert [page.rotation() for page in pages] == [0, 0, 180]
    assert pages[1].media_box() == pages[0].crop_box()
    with pytest.raises(ValueError):
        pyodr.write_pdf([blank])
    with pytest.raises(ValueError):
        pyodr.write_pdf([turned.rotated(45)])
