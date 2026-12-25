package app.opendocument.core;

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
    return annotateNative(handle(), annotations);
  }

  /**
   * A new pdf, without encryption, of the pages {@code annotations} arranges, with its marks. Also
   * works where {@link #isAnnotatable} is false.
   *
   * @param annotations the payload {@link #annotate} takes; without {@code pages}, all of them.
   */
  public byte[] exportPages(String annotations) {
    return exportPagesNative(handle(), annotations);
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

  private native long documentNative(long handle, long logger);

  private native long decryptPdfFileNative(long handle, String password);

  private native byte[] annotateNative(long handle, String annotations);

  private native byte[] exportPagesNative(long handle, String annotations);

  private native boolean isAnnotatableNative(long handle);

  private native PdfPermissions permissionsNative(long handle);
}
