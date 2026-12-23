package app.opendocument.core;

/** Mirrors {@code odr::LineCap}; constant order must match the C++ declaration. */
public enum LineCap {
  BUTT, ROUND, SQUARE;

  static LineCap fromNative(int code) {
    return code < 0 ? null : values()[code];
  }
}
