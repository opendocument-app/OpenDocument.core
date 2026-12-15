package app.opendocument.core;

/**
 * What one {@link HtmlView} shows. Mirrors {@code odr::HtmlViewKind}; constant order must match the
 * C++ declaration.
 */
public enum HtmlViewKind {
  /** All of it, also of a file that is no document. */
  DOCUMENT,
  SLIDE,
  SHEET,
  /** Of a drawing or a pdf. */
  PAGE;

  static HtmlViewKind fromNative(int code) {
    return code < 0 ? null : values()[code];
  }
}
