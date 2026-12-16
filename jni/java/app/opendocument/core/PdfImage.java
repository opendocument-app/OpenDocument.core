package app.opendocument.core;

/** An image XObject. Mirrors {@code odr::PdfImage}. */
public final class PdfImage extends NativeResource {
  PdfImage(long handle) {
    super(handle, null, PdfImage::destroy);
  }

  public PdfObjectReference reference() {
    return referenceNative(handle());
  }

  /** In samples, {@code /Width}; 0 where the file states none. */
  public long width() {
    return widthNative(handle());
  }

  /** In samples, {@code /Height}; 0 where the file states none. */
  public long height() {
    return heightNative(handle());
  }

  /**
   * The image as a browser shows it: a jpeg, converted to rgb where needed, without its soft mask,
   * or a png with its mask applied. Empty for a stencil mask and where the image cannot be
   * decoded.
   */
  public byte[] data() {
    return dataNative(handle());
  }

  /** {@code image/jpeg} or {@code image/png}; empty with {@link #data}. */
  public String mimeType() {
    return mimeTypeNative(handle());
  }

  public PdfObject object() {
    return objectNative(handle());
  }

  @Override
  public boolean equals(Object other) {
    if (!(other instanceof PdfImage image)) {
      return false;
    }
    try {
      return equalsNative(handle(), image.handle());
    } finally {
      image.keepAlive();
    }
  }

  @Override
  public int hashCode() {
    return reference().hashCode();
  }

  private static native void destroy(long handle);

  private native boolean equalsNative(long handle, long other);

  private native PdfObjectReference referenceNative(long handle);

  private native long widthNative(long handle);

  private native long heightNative(long handle);

  private native byte[] dataNative(long handle);

  private native String mimeTypeNative(long handle);

  private native PdfObject objectNative(long handle);
}
