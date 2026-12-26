package app.opendocument.core;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import java.util.Collections;
import java.util.Map;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

class PdfFileTest {
  @TempDir Path tempDir;

  private static final String HIGHLIGHT =
      "{\"version\": 1, \"annotations\": [{\"page\": 0, \"type\": \"highlight\","
          + " \"quads\": [[72, 700, 300, 700, 72, 688, 300, 688]],"
          + " \"color\": [1, 0.9, 0.2]}]}";

  @Test
  void annotateAppendsToTheSource() throws IOException {
    Path pdf = TestFiles.pdfFile(tempDir);
    byte[] source = Files.readAllBytes(pdf);

    try (DecodedFile file = Odr.open(pdf.toString())) {
      PdfFile pdfFile = file.asPdfFile();
      assertNull(pdfFile.permissions());
      assertTrue(pdfFile.isAnnotatable());
      byte[] result = pdfFile.annotate(HIGHLIGHT);

      assertTrue(result.length > source.length);
      // the source is copied and the annotation appended after it
      assertArrayEquals(source, Arrays.copyOf(result, source.length));
      String text = new String(result, StandardCharsets.ISO_8859_1);
      assertTrue(text.contains("/Highlight"));
      assertTrue(text.contains("/Subtype /Form"));
    }
  }

  @Test
  void annotateRefusesAPayloadItDoesNotUnderstand() throws IOException {
    Path pdf = TestFiles.pdfFile(tempDir);
    try (DecodedFile file = Odr.open(pdf.toString())) {
      PdfFile pdfFile = file.asPdfFile();
      assertThrows(OdrException.class, () -> pdfFile.annotate("{\"version\": 4}"));
      assertThrows(OdrException.class, () -> pdfFile.annotate("not json"));
    }
  }

  @Test
  void takesPagesOfAnotherPdf() throws IOException {
    Path pdf = TestFiles.pdfFile(tempDir);
    Path annotated = tempDir.resolve("annotated.pdf");
    Path exported = tempDir.resolve("exported.pdf");
    String payload =
        "{\"version\": 3, \"pages\": [{\"page\": 0}, {\"source\": \"a\", \"page\": 0}]}";
    try (DecodedFile file = Odr.open(pdf.toString());
        DecodedFile other = Odr.open(pdf.toString())) {
      PdfFile pdfFile = file.asPdfFile();
      Map<String, PdfFile> sources = Collections.singletonMap("a", other.asPdfFile());
      Files.write(annotated, pdfFile.annotate(payload, sources));
      Files.write(exported, pdfFile.exportPages(payload, sources));
      assertThrows(OdrException.class, () -> pdfFile.annotate(payload));
    }
    for (Path path : Arrays.asList(annotated, exported)) {
      try (DecodedFile file = Odr.open(path.toString());
          PdfDocument document = file.asPdfFile().document()) {
        assertEquals(2, document.pageCount());
      }
    }
  }

  @Test
  void exportPagesWritesANewFile() throws IOException {
    Path pdf = TestFiles.pdfFile(tempDir);
    Path copy = tempDir.resolve("copy.pdf");
    try (DecodedFile file = Odr.open(pdf.toString())) {
      PdfFile pdfFile = file.asPdfFile();
      Files.write(
          copy,
          pdfFile.exportPages("{\"version\": 2, \"pages\": [{\"page\": 0}, {\"page\": 0}]}"));
      assertThrows(
          OdrException.class,
          () -> pdfFile.exportPages("{\"version\": 2, \"pages\": [{\"page\": 9}]}"));
    }
    try (DecodedFile file = Odr.open(copy.toString());
        PdfDocument document = file.asPdfFile().document()) {
      assertEquals(2, document.pageCount());
    }
  }
}
