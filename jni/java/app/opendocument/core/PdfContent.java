package app.opendocument.core;

/**
 * One thing a page paints, in paint order. Mirrors {@code odr::PdfContent}: it is a {@link
 * PdfText}, {@link PdfPath}, {@link PdfImageDraw}, {@link PdfShadingFill} or {@link PdfGroup}.
 */
public abstract class PdfContent extends NativeResource {
  PdfContent(long handle) {
    super(handle, null, PdfContent::destroy);
  }

  private static native void destroy(long handle);
}
