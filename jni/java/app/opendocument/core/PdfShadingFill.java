package app.opendocument.core;

/** A shading painted over the clip by {@code sh}. Mirrors {@code odr::PdfShadingFill}. */
public final class PdfShadingFill extends PdfContent {
  PdfShadingFill(long handle) {
    super(handle);
  }

  /** Shading space to user space. */
  public PdfMatrix transform() {
    return transformNative(handle());
  }

  public double alpha() {
    return alphaNative(handle());
  }

  private native PdfMatrix transformNative(long handle);

  private native double alphaNative(long handle);
}
