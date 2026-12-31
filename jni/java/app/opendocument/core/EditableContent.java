package app.opendocument.core;

/**
 * What a user can change in a file so that it can be written back. Mirrors {@code
 * odr::EditableContent}; constant order must match the C++ declaration.
 */
public enum EditableContent {
  NONE,
  /** The whole text, with {@link TextFile#edit(String)}. */
  TEXT,
  /** With {@link Document#edit(String)}. */
  DOCUMENT,
  /** Annotations, with {@link PdfFile#annotate}. */
  MARKS;

  static EditableContent fromNative(int code) {
    return code < 0 ? null : values()[code];
  }

  int toNative() {
    return ordinal();
  }
}
