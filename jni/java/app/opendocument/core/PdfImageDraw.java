package app.opendocument.core;

/** An image painted by {@code Do} or written inline. Mirrors {@code odr::PdfImageDraw}. */
public final class PdfImageDraw extends PdfContent {
  PdfImageDraw(long handle) {
    super(handle);
  }

  /** The image's unit square to user space. */
  public PdfMatrix transform() {
    return transformNative(handle());
  }

  public double alpha() {
    return alphaNative(handle());
  }

  /** As {@link PdfImage#data}, with a stencil mask painted in its colour. */
  public byte[] data() {
    return dataNative(handle());
  }

  public String mimeType() {
    return mimeTypeNative(handle());
  }

  /** {@code null} for an inline image and a stencil mask. */
  public PdfImage image() {
    return imageNative(handle());
  }

  private native PdfMatrix transformNative(long handle);

  private native double alphaNative(long handle);

  private native byte[] dataNative(long handle);

  private native String mimeTypeNative(long handle);

  private native PdfImage imageNative(long handle);
}
