package app.opendocument.core;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertInstanceOf;
import static org.junit.jupiter.api.Assertions.assertNotEquals;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import java.util.List;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

class PdfDocumentTest {
  @TempDir Path tempDir;

  private PdfDocument open() throws IOException {
    Path pdf = TestFiles.twoPagePdfFile(tempDir);
    try (DecodedFile file = Odr.open(pdf.toString())) {
      return file.asPdfFile().document();
    }
  }

  private static PdfRect rect(double x1, double y1, double x2, double y2) {
    return new PdfRect(x1, y1, x2, y2);
  }

  @Test
  void readsThePageTree() throws IOException {
    PdfDocument document = open();

    assertEquals(2, document.pageCount());
    PdfPage first = document.page(0);
    assertEquals(0, first.index());
    assertEquals(new PdfObjectReference(3, 0), first.reference());
    assertEquals(rect(0, 0, 200, 300), first.mediaBox());
    assertEquals(rect(10, 10, 190, 290), first.cropBox());
    assertEquals(180, first.cropBox().width());
    assertEquals(90, first.rotation());

    PdfPage second = document.pages().get(1);
    assertEquals(second.mediaBox(), second.cropBox());
    assertTrue(second.annotations().isEmpty());
    assertTrue(second.content().isEmpty());

    assertEquals(first, document.page(0));
    assertNotEquals(first, second);
    assertThrows(IndexOutOfBoundsException.class, () -> document.page(2));
  }

  @Test
  void readsObjects() throws IOException {
    PdfDocument document = open();

    PdfObject root = document.trailer().get("Root");
    assertEquals(PdfObjectType.REFERENCE, root.type());
    assertEquals(new PdfObjectReference(1, 0), root.asReference());
    assertEquals("1 0 R", root.asReference().toString());

    PdfObject catalog = document.catalog();
    assertEquals(Arrays.asList("Pages", "Type"), catalog.keys());
    assertTrue(catalog.get("Missing").isNull());

    PdfObject pages = catalog.get("Pages").resolve();
    assertEquals(2, pages.get("Count").asInteger());
    assertEquals(2, pages.get("Kids").size());
    assertEquals(new PdfObjectReference(4, 0), pages.get("Kids").at(1).asReference());
    assertThrows(IndexOutOfBoundsException.class, () -> pages.get("Kids").at(2));

    PdfObject font = document.object(new PdfObjectReference(5));
    assertEquals("Helvetica", font.get("BaseFont").asName());
    OdrException error =
        assertThrows(OdrException.class, () -> font.get("BaseFont").asString());
    assertEquals(41, error.getCode()); // odr::ErrorCode::value_not_stated

    assertTrue(document.object(new PdfObjectReference(99)).isNull());
    assertArrayEquals(
        "Note".getBytes(StandardCharsets.US_ASCII),
        document.object(new PdfObjectReference(8)).get("Contents").asString());
  }

  @Test
  void readsAnnotations() throws IOException {
    List<PdfAnnotation> annotations = open().page(0).annotations();
    assertEquals(2, annotations.size());

    PdfAnnotation highlight = annotations.get(0);
    assertEquals(new PdfObjectReference(8, 0), highlight.reference());
    assertEquals("Highlight", highlight.subtype());
    assertEquals(rect(10, 20, 100, 50), highlight.rect());
    assertEquals("Note", highlight.contents());
    assertEquals(0xff0000, highlight.color().rgb());
    assertTrue(highlight.content().isEmpty());
    assertEquals("Highlight", highlight.object().get("Subtype").asName());

    PdfAnnotation link = annotations.get(1);
    assertNull(link.reference());
    assertEquals("Link", link.subtype());
    assertEquals("ä", link.contents());
    assertNull(link.color());
  }

  @Test
  void readsFontsAndImages() throws IOException {
    PdfPage page = open().page(0);

    List<PdfFont> fonts = page.fonts();
    assertEquals(1, fonts.size());
    assertEquals(new PdfObjectReference(5, 0), fonts.get(0).reference());
    assertEquals("Type1", fonts.get(0).subtype());
    assertEquals("Helvetica", fonts.get(0).name());
    assertFalse(fonts.get(0).isEmbedded());

    List<PdfImage> images = page.images();
    assertEquals(1, images.size());
    PdfImage image = images.get(0);
    assertEquals(new PdfObjectReference(7, 0), image.reference());
    assertEquals(1, image.width());
    assertEquals(1, image.height());
    assertEquals("image/png", image.mimeType());
    assertEquals((byte) 0x89, image.data()[0]);
    assertEquals("Image", image.object().get("Subtype").asName());
  }

  @Test
  void readsPageContent() throws IOException {
    PdfPage page = open().page(0);
    List<PdfContent> content = page.content();
    assertEquals(4, content.size());

    PdfPath line = assertInstanceOf(PdfPath.class, content.get(0));
    assertTrue(line.stroke());
    assertFalse(line.fill());
    assertEquals(0xff0000, line.strokeColor().rgb());
    assertEquals(2, line.lineWidth());
    assertEquals(PdfLineCap.ROUND, line.lineCap());
    assertEquals(1, line.subpaths().size());
    PdfSubpath subpath = line.subpaths().get(0);
    assertEquals(new PdfPoint(10, 10), subpath.start);
    assertEquals(PdfPathSegmentType.LINE, subpath.segments.get(0).type);
    assertEquals(new PdfPoint(50, 50), subpath.segments.get(0).end);

    PdfPath curve = assertInstanceOf(PdfPath.class, content.get(1));
    assertTrue(curve.fill());
    assertFalse(curve.hasFillPattern());
    assertEquals(0x0000ff, curve.fillColor().rgb());
    PdfPathSegment cubic = curve.subpaths().get(0).segments.get(0);
    assertEquals(PdfPathSegmentType.CUBIC, cubic.type);
    assertEquals(new PdfPoint(20, 30), cubic.control1);

    PdfText text = assertInstanceOf(PdfText.class, content.get(2));
    assertEquals("Hello", text.text());
    assertEquals(12, text.size());
    assertEquals(20, text.transform().e);
    assertEquals(30, text.transform().f);
    assertTrue(text.width() > 0);
    assertEquals(PdfTextRenderingMode.FILL, text.renderingMode());
    assertEquals(page.fonts().get(0), text.font());

    PdfImageDraw draw = assertInstanceOf(PdfImageDraw.class, content.get(3));
    assertEquals(new PdfMatrix(10, 0, 0, 10, 60, 60), draw.transform());
    assertEquals(page.images().get(0), draw.image());
    assertArrayEquals(page.images().get(0).data(), draw.data());
  }

  @Test
  void handlesOutliveTheFileAndDocument() throws IOException {
    List<PdfAnnotation> annotations;
    try (PdfDocument document = open()) {
      annotations = document.page(0).annotations();
    }
    assertEquals("Note", annotations.get(0).contents());
  }

  @Test
  void writesPagesOfSeveralDocuments() throws IOException {
    Path path = tempDir.resolve("written.pdf");
    PdfPageEdit blank = PdfPageEdit.blank();
    PdfPageEdit turned;
    try (PdfDocument document = open();
        PdfDocument other = open()) {
      turned = PdfPageEdit.of(document.page(0)).rotated(90);
      assertEquals(document.page(0), turned.page());
      assertNull(blank.page());
      Files.write(
          path, Odr.writePdf(Arrays.asList(PdfPageEdit.of(other.page(1)), blank, turned)));
    }
    try (DecodedFile file = Odr.open(path.toString());
        PdfDocument written = file.asPdfFile().document()) {
      assertEquals(3, written.pageCount());
      assertEquals(180, written.page(2).rotation());
    }
    assertThrows(OdrException.class, () -> Odr.writePdf(Arrays.asList(blank)));
    assertThrows(OdrException.class, () -> Odr.writePdf(Arrays.asList(turned.rotated(45))));
  }
}
