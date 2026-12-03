package app.opendocument.core;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/**
 * A parsed pdf, read-only. Mirrors {@code odr::PdfDocument}. Its handles share the parse, so each
 * outlives this wrapper; one document and its handles are used from one thread at a time.
 */
public final class PdfDocument extends NativeResource {
  PdfDocument(long handle) {
    super(handle, null, PdfDocument::destroy);
  }

  public int pageCount() {
    return pageCountNative(handle());
  }

  /** Throws {@link IndexOutOfBoundsException} past the last page. */
  public PdfPage page(int index) {
    return pageNative(handle(), index);
  }

  public List<PdfPage> pages() {
    return Collections.unmodifiableList(Arrays.asList(pagesNative(handle())));
  }

  public PdfObject trailer() {
    return trailerNative(handle());
  }

  public PdfObject catalog() {
    return catalogNative(handle());
  }

  /** A null object for a free or absent reference. */
  public PdfObject object(PdfObjectReference reference) {
    return objectNative(handle(), reference.id, reference.generation);
  }

  private static native void destroy(long handle);

  private native int pageCountNative(long handle);

  private native PdfPage pageNative(long handle, int index);

  private native PdfPage[] pagesNative(long handle);

  private native PdfObject trailerNative(long handle);

  private native PdfObject catalogNative(long handle);

  private native PdfObject objectNative(long handle, long id, int generation);
}
