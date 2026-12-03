package app.opendocument.core;

/** Mirrors {@code odr::PdfTextRenderingMode}, {@code Tr}; constant order must match the C++ declaration. */
public enum PdfTextRenderingMode {
  FILL, STROKE, FILL_STROKE, INVISIBLE, FILL_CLIP, STROKE_CLIP, FILL_STROKE_CLIP, CLIP;

  static PdfTextRenderingMode fromNative(int code) {
    return code < 0 ? null : values()[code];
  }
}
