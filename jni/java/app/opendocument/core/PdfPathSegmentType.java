package app.opendocument.core;

/** Mirrors {@code odr::PdfPathSegmentType}; constant order must match the C++ declaration. */
public enum PdfPathSegmentType {
  LINE, CUBIC;

  static PdfPathSegmentType fromNative(int code) {
    return code < 0 ? null : values()[code];
  }
}
