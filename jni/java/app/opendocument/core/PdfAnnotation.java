package app.opendocument.core;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/** An annotation of a page. Mirrors {@code odr::PdfAnnotation}. */
public final class PdfAnnotation extends NativeResource {
  PdfAnnotation(long handle) {
    super(handle, null, PdfAnnotation::destroy);
  }

  /** {@code null} for an annotation written directly into the page's {@code /Annots}. */
  public PdfObjectReference reference() {
    return referenceNative(handle());
  }

  /** {@code /Subtype}; empty where the file states none. */
  public String subtype() {
    return subtypeNative(handle());
  }

  /** {@code null} where the file states none. */
  public PdfRect rect() {
    return rectNative(handle());
  }

  /** {@code /Contents}, or {@code null} where the file states none. */
  public String contents() {
    return contentsNative(handle());
  }

  /** {@code null} where {@code /C} is absent or empty, which means transparent. */
  public Color color() {
    return colorNative(handle());
  }

  /** What its normal appearance paints, in the page's user space. */
  public List<PdfContent> content() {
    return Collections.unmodifiableList(Arrays.asList(contentNative(handle())));
  }

  public PdfObject object() {
    return objectNative(handle());
  }

  @Override
  public boolean equals(Object other) {
    if (!(other instanceof PdfAnnotation annotation)) {
      return false;
    }
    try {
      return equalsNative(handle(), annotation.handle());
    } finally {
      annotation.keepAlive();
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

  private native PdfRect rectNative(long handle);

  private native String contentsNative(long handle);

  private native Color colorNative(long handle);

  private native PdfContent[] contentNative(long handle);

  private native PdfObject objectNative(long handle);
}
