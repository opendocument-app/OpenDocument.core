package app.opendocument.core;

/**
 * Entry points for plain-text translation (mirrors the {@code odr::text} namespace): the text in
 * reading order, for speech or search. {@link FileTypeCapabilities#translateText} says which file
 * types write any.
 */
public final class PlainText {
  static {
    NativeLibrary.load();
  }

  private PlainText() {}

  // The handles below go into a static native as arguments, so no receiver holds
  // the wrapper for the duration - keepAlive() does.

  /** The text of a decoded file. */
  public static String translate(DecodedFile file) {
    try {
      return translateFile(file.handle());
    } finally {
      file.keepAlive();
    }
  }

  /** The text of a document. */
  public static String translate(Document document) {
    try {
      return translateDocument(document.handle());
    } finally {
      document.keepAlive();
    }
  }

  private static native String translateFile(long fileHandle);

  private static native String translateDocument(long documentHandle);
}
