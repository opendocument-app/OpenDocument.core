package app.opendocument.core;

/** Mirrors {@code odr::ListNumberFormat}; constant order must match the C++ declaration. */
public enum ListNumberFormat {
  NONE,
  BULLET,
  DECIMAL,
  DECIMAL_ZERO,
  LETTER_LOWER,
  LETTER_UPPER,
  ROMAN_LOWER,
  ROMAN_UPPER;

  static ListNumberFormat fromNative(int code) {
    return code < 0 ? null : values()[code];
  }

  int toNative() {
    return ordinal();
  }
}
