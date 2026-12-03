package app.opendocument.core;

/** A font a page names in its resources. Mirrors {@code odr::PdfFont}. */
public final class PdfFont extends NativeResource {
  PdfFont(long handle) {
    super(handle, null, PdfFont::destroy);
  }

  /** {@code null} for a font written directly into its resource dictionary. */
  public PdfObjectReference reference() {
    return referenceNative(handle());
  }

  /** {@code /Subtype}: {@code Type1}, {@code TrueType}, {@code Type0}, {@code Type3}, ... */
  public String subtype() {
    return subtypeNative(handle());
  }

  /** {@code /BaseFont}, with a subset's tag, or {@code null} where the font states none. */
  public String name() {
    return nameNative(handle());
  }

  /** Whether the file carries the font program, or a Type3 font its glyphs. */
  public boolean isEmbedded() {
    return isEmbeddedNative(handle());
  }

  public PdfObject object() {
    return objectNative(handle());
  }

  @Override
  public boolean equals(Object other) {
    if (!(other instanceof PdfFont font)) {
      return false;
    }
    try {
      return equalsNative(handle(), font.handle());
    } finally {
      font.keepAlive();
    }
  }

  @Override
  public int hashCode() {
    PdfObjectReference reference = reference();
    return reference == null ? 0 : reference.hashCode();
  }

  private static native void destroy(long handle);

  private native boolean equalsNative(long handle, long other);

  private native PdfObjectReference referenceNative(long handle);

  private native String subtypeNative(long handle);

  private native String nameNative(long handle);

  private native boolean isEmbeddedNative(long handle);

  private native PdfObject objectNative(long handle);
}
