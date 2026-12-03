package app.opendocument.core;

/** Mirrors {@code odr::PdfLineCap}, {@code J}; constant order must match the C++ declaration. */
public enum PdfLineCap {
  BUTT, ROUND, PROJECTING_SQUARE;

  static PdfLineCap fromNative(int code) {
    return code < 0 ? null : values()[code];
  }
}
