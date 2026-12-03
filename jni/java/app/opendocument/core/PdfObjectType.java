package app.opendocument.core;

/** Mirrors {@code odr::PdfObjectType}; constant order must match the C++ declaration. */
public enum PdfObjectType {
  NULL, BOOLEAN, INTEGER, REAL, STRING, NAME, ARRAY, DICTIONARY, REFERENCE;

  static PdfObjectType fromNative(int code) {
    return code < 0 ? null : values()[code];
  }
}
