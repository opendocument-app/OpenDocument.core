package app.opendocument.core;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/** A page. Mirrors {@code odr::PdfPage}. */
public final class PdfPage extends NativeResource {
  PdfPage(long handle) {
    super(handle, null, PdfPage::destroy);
  }

  /** Its place in the document, from 0. */
  public int index() {
    return indexNative(handle());
  }

  public PdfObjectReference reference() {
    return referenceNative(handle());
  }

  /** Inherited where the page states none; US Letter where no ancestor does. */
  public PdfRect mediaBox() {
    return mediaBoxNative(handle());
  }

  /** What a viewer shows; the media box where the page states none. */
  public PdfRect cropBox() {
    return cropBoxNative(handle());
  }

  /** Clockwise, as displayed: 0, 90, 180 or 270. */
  public int rotation() {
    return rotationNative(handle());
  }

  public List<PdfAnnotation> annotations() {
    return Collections.unmodifiableList(Arrays.asList(annotationsNative(handle())));
  }

  /** The fonts its resources name, by resource name. */
  public List<PdfFont> fonts() {
    return Collections.unmodifiableList(Arrays.asList(fontsNative(handle())));
  }

  /** The images its resources name, by resource name. */
  public List<PdfImage> images() {
    return Collections.unmodifiableList(Arrays.asList(imagesNative(handle())));
  }

  /** What its content stream paints, in paint order. Extracted on each call. */
  public List<PdfContent> content() {
    return Collections.unmodifiableList(Arrays.asList(contentNative(handle())));
  }

  public PdfObject object() {
    return objectNative(handle());
  }

  @Override
  public boolean equals(Object other) {
    if (!(other instanceof PdfPage page)) {
      return false;
    }
    try {
      return equalsNative(handle(), page.handle());
    } finally {
      page.keepAlive();
    }
  }

  @Override
  public int hashCode() {
    return index();
  }

  private static native void destroy(long handle);

  private native boolean equalsNative(long handle, long other);

  private native int indexNative(long handle);

  private native PdfObjectReference referenceNative(long handle);

  private native PdfRect mediaBoxNative(long handle);

  private native PdfRect cropBoxNative(long handle);

  private native int rotationNative(long handle);

  private native PdfAnnotation[] annotationsNative(long handle);

  private native PdfFont[] fontsNative(long handle);

  private native PdfImage[] imagesNative(long handle);

  private native PdfContent[] contentNative(long handle);

  private native PdfObject objectNative(long handle);
}
