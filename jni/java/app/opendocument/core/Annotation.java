package app.opendocument.core;

/** A comment on the text, its paragraphs as children. Mirrors {@code odr::Annotation}. */
public final class Annotation extends Element {
  Annotation(long handle, Object owner) {
    super(handle, owner);
  }

  /** Who wrote it, or null where the file does not say. */
  public String author() {
    return authorNative(handle());
  }

  /** When, as the file writes it, or null where it does not say. */
  public String date() {
    return dateNative(handle());
  }

  private native String authorNative(long handle);

  private native String dateNative(long handle);
}
