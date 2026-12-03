package app.opendocument.core;

import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

/**
 * The suite's input files.
 *
 * <p>The document is {@code odt/mixed-layout.odt} from <a
 * href="https://github.com/opendocument-app/OpenDocument.test">OpenDocument.test</a>, carried here
 * as a resource next to this class: {@code test/data/} is fetched by {@code cmake/test_data.cmake}
 * and an android build tree never sees it. 9 KB of real LibreOffice output, and it replaced a
 * document this fixture built with {@code ZipOutputStream} — which only ever proved that odrcore
 * could read back what the test had written. Text and CSV need no container, so those stay inline.
 *
 * <p>Shared by the host junit suite ({@code jni/tests}) and the instrumented suite of the AAR
 * ({@code android/}), so it stays within what android API 26 offers — no {@code Path.of}, no {@code
 * Files.writeString}, no {@code String.formatted}.
 */
final class TestFiles {
  static final String ODT_RESOURCE = "mixed-layout.odt";

  /** {@code ods/span.ods} from the same repository; A1 holds "a". */
  static final String ODS_RESOURCE = "span.ods";

  /**
   * The text of the document, node by node in document order. Each paragraph is a run and a span,
   * so the numbers are their own text elements — and the runs keep their trailing space.
   */
  static final List<String> ODT_TEXT =
      Arrays.asList("Portrait ", "1", "Portrait ", "2", "Landscape ", "1", "Portrait ", "3");

  /**
   * A word of the document, found in the element tree and in the rendered HTML alike. A whole run
   * would not do for the latter: the renderer writes its trailing space as {@code &nbsp;}.
   */
  static final String ODT_WORD = "Landscape";

  /** Non-BMP, to exercise the UTF-8 ↔ UTF-16 conversion of the JNI string helpers. */
  static final String TXT_CONTENT = "hello text file\nsecond line äöü 😀\n";

  /** The OpenDocument text file, unpacked from the classpath into {@code directory}. */
  static Path odtFile(Path directory) throws IOException {
    Path path = directory.resolve(ODT_RESOURCE);
    try (InputStream stream = TestFiles.class.getResourceAsStream(ODT_RESOURCE)) {
      if (stream == null) {
        throw new IOException(ODT_RESOURCE + " is missing from the test classpath");
      }
      Files.copy(stream, path, StandardCopyOption.REPLACE_EXISTING);
    }
    return path;
  }

  /** The OpenDocument spreadsheet, unpacked from the classpath into {@code directory}. */
  static Path odsFile(Path directory) throws IOException {
    Path path = directory.resolve(ODS_RESOURCE);
    try (InputStream stream = TestFiles.class.getResourceAsStream(ODS_RESOURCE)) {
      if (stream == null) {
        throw new IOException(ODS_RESOURCE + " is missing from the test classpath");
      }
      Files.copy(stream, path, StandardCopyOption.REPLACE_EXISTING);
    }
    return path;
  }

  static Path csvFile(Path directory) throws IOException {
    Path path = directory.resolve("table.csv");
    write(path, "name,value\nalpha,1\nbeta,2\n");
    return path;
  }

  static Path txtFile(Path directory) throws IOException {
    Path path = directory.resolve("note.txt");
    write(path, TXT_CONTENT);
    return path;
  }

  static Path missingRootFile(Path directory) throws IOException {
    Path path = directory.resolve("missing-root.fodt");
    write(
        path,
        "<?xml version=\"1.0\"?>"
            + "<office:document xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\""
            + " office:mimetype=\"application/vnd.oasis.opendocument.text\" office:version=\"1.3\">"
            + "<office:body/></office:document>");
    return path;
  }

  /** A one-page pdf. */
  static Path pdfFile(Path directory) throws IOException {
    return pdf(
        directory.resolve("minimal.pdf"),
        Arrays.asList(
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
                + "/Resources << >> /Contents 4 0 R >>",
            "<< /Length 5 >>\nstream\nBT ET\nendstream"));
  }

  /**
   * Two pages under one inheriting {@code Pages}; the first paints a line, a curve, a run of text
   * and an image, and carries two annotations. The same file as {@code two_pages()} in {@code
   * test/src/pdf_document_test.cpp}.
   */
  static Path twoPagePdfFile(Path directory) throws IOException {
    return pdf(
        directory.resolve("two-pages.pdf"),
        Arrays.asList(
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 /MediaBox [0 0 200 300] >>",
            "<< /Type /Page /Parent 2 0 R /CropBox [190 290 10 10] /Rotate 90 "
                + "/Resources << /Font << /F1 5 0 R >> /XObject << /Im1 7 0 R >> >> "
                + "/Contents 6 0 R /Annots [8 0 R << /Type /Annot /Subtype /Link "
                + "/Rect [0 0 1 1] /Contents <FEFF00E4> >>] >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources << >> >>",
            "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
            stream(
                "",
                "q 1 0 0 RG 2 w 1 J 10 10 m 50 50 l S Q\n"
                    + "q 0 0 1 rg 10 10 m 20 30 30 30 40 10 c f Q\n"
                    + "BT /F1 12 Tf 20 30 Td (Hello) Tj ET\n"
                    + "q 10 0 0 10 60 60 cm /Im1 Do Q\n"),
            stream(
                "/Type /XObject /Subtype /Image /Width 1 /Height 1 "
                    + "/ColorSpace /DeviceRGB /BitsPerComponent 8",
                "\u00ff\u0000\u0000"),
            "<< /Type /Annot /Subtype /Highlight /Rect [100 50 10 20] "
                + "/Contents (Note) /C [1 0 0] >>"));
  }

  /** A stream object; each char of {@code data} is one byte. */
  private static String stream(String entries, String data) {
    return "<< " + entries + " /Length " + data.length() + " >>\nstream\n" + data + "\nendstream";
  }

  /** A pdf of {@code objects}, its cross-reference offsets computed so they are right. */
  private static Path pdf(Path path, List<String> objects) throws IOException {
    StringBuilder out = new StringBuilder("%PDF-1.7\n");
    int[] offsets = new int[objects.size()];
    for (int i = 0; i < objects.size(); ++i) {
      offsets[i] = out.length();
      out.append(i + 1).append(" 0 obj\n").append(objects.get(i)).append("\nendobj\n");
    }
    int start = out.length();
    out.append("xref\n0 ").append(objects.size() + 1).append("\n0000000000 65535 f \n");
    for (int offset : offsets) {
      out.append(String.format(Locale.ROOT, "%010d 00000 n \n", offset));
    }
    out.append("trailer\n<< /Size ").append(objects.size() + 1).append(" /Root 1 0 R >>\n");
    out.append("startxref\n").append(start).append("\n%%EOF\n");

    // one byte per char, so the offsets above are byte offsets
    Files.write(path, out.toString().getBytes(StandardCharsets.ISO_8859_1));
    return path;
  }

  private static void write(Path path, String content) throws IOException {
    Files.write(path, content.getBytes(StandardCharsets.UTF_8));
  }

  private TestFiles() {}
}
