package app.opendocument.core;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.IOException;
import java.nio.file.Path;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

class PlainTextTest {
  @TempDir Path tempDir;

  @Test
  void textOfADocumentFile() throws IOException {
    try (DecodedFile file = Odr.open(TestFiles.odtFile(tempDir).toString())) {
      assertTrue(file.capabilities().translateText);
      assertTrue(PlainText.translate(file).contains(TestFiles.ODT_WORD));
    }
  }

  @Test
  void textOfADocument() throws IOException {
    try (DecodedFile file = Odr.open(TestFiles.odtFile(tempDir).toString());
        Document document = file.asDocumentFile().document()) {
      assertTrue(PlainText.translate(document).contains(TestFiles.ODT_WORD));
    }
  }

  @Test
  void textOfASheet() throws IOException {
    try (DecodedFile file = Odr.open(TestFiles.csvFile(tempDir).toString())) {
      assertEquals("name\tvalue\nalpha\t1\nbeta\t2\n", PlainText.translate(file));
    }
  }

  @Test
  void textOfATextFile() throws IOException {
    try (DecodedFile file = Odr.open(TestFiles.txtFile(tempDir).toString())) {
      assertEquals(TestFiles.TXT_CONTENT, PlainText.translate(file));
    }
  }
}
