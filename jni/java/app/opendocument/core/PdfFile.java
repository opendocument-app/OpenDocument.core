package app.opendocument.core;

import java.util.Collections;
import java.util.Map;

/** A decoded PDF file. Mirrors {@code odr::PdfFile}. */
public final class PdfFile extends DecodedFile {
  PdfFile(long handle) {
    super(handle);
  }

  /** Returns a decrypted copy of this file. */
  @Override
  public PdfFile decrypt(String password) {
    return new PdfFile(decryptPdfFileNative(handle(), password));
  }

  /** Whether this file can take annotations. */
  public boolean isAnnotatable() {
    return isAnnotatableNative(handle());
  }

  /** The permissions {@code /P} states, or {@code null} without an {@code /Encrypt}. */
  public PdfPermissions permissions() {
    return permissionsNative(handle());
  }

  /**
   * Applies markup annotations and returns the annotated pdf.
   *
   * @param annotations the payload the rendered page's {@code
   *     odr.annotation.getAnnotations()} collects.
   */
  public byte[] annotate(String annotations) {
    return annotate(annotations, Collections.<String, PdfFile>emptyMap());
  }

  /**
   * As {@link #annotate(String)}, with pages of other pdfs, from version 3 on.
   *
   * @param sources the other pdfs by name. <code>{"source": "invoice", "page": 4}</code> in {@code
   *     pages} is page 4 of the one called {@code invoice}.
   */
  public byte[] annotate(String annotations, Map<String, PdfFile> sources) {
    try {
      return annotateNative(handle(), annotations, names(sources), handles(sources));
    } finally {
      keepAlive(sources);
    }
  }

  /**
   * A new pdf, without encryption, of the picked pages with their marks. Also works where {@link
   * #isAnnotatable} is false.
   *
   * @param edits the JSON {@link #annotate} takes. Its {@code pages} lists the pages in order, each
   *     <code>{"page": index}</code> or <code>{"blank": true}</code>, optionally with {@code
   *     rotate} degrees; without it, all are written.
   */
  public byte[] exportPages(String edits) {
    return exportPages(edits, Collections.<String, PdfFile>emptyMap());
  }

  /**
   * As {@link #exportPages(String)}, with pages of other pdfs, which {@code edits} names as in
   * {@link #annotate(String, Map)}.
   */
  public byte[] exportPages(String edits, Map<String, PdfFile> sources) {
    try {
      return exportPagesNative(handle(), edits, names(sources), handles(sources));
    } finally {
      keepAlive(sources);
    }
  }

  /** Parses the file again, for a read-only view of its pages and objects. */
  public PdfDocument document() {
    return new PdfDocument(documentNative(handle(), 0));
  }

  public PdfDocument document(Logger logger) {
    try {
      return new PdfDocument(documentNative(handle(), logger.handle()));
    } finally {
      logger.keepAlive();
    }
  }

  private static String[] names(Map<String, PdfFile> files) {
    return files.keySet().toArray(new String[0]);
  }

  /** In the order of {@link #names}. */
  private static long[] handles(Map<String, PdfFile> files) {
    long[] result = new long[files.size()];
    int i = 0;
    for (PdfFile file : files.values()) {
      result[i++] = file.handle();
    }
    return result;
  }

  private static void keepAlive(Map<String, PdfFile> files) {
    for (PdfFile file : files.values()) {
      file.keepAlive();
    }
  }

  private native long documentNative(long handle, long logger);

  private native long decryptPdfFileNative(long handle, String password);

  private native byte[] annotateNative(
      long handle, String annotations, String[] names, long[] sources);

  private native byte[] exportPagesNative(
      long handle, String edits, String[] names, long[] sources);

  private native boolean isAnnotatableNative(long handle);

  private native PdfPermissions permissionsNative(long handle);
}
