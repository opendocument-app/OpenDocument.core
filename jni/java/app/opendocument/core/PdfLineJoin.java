package app.opendocument.core;

/** Mirrors {@code odr::PdfLineJoin}, {@code j}; constant order must match the C++ declaration. */
public enum PdfLineJoin {
  MITER, ROUND, BEVEL;

  static PdfLineJoin fromNative(int code) {
    return code < 0 ? null : values()[code];
  }
}
