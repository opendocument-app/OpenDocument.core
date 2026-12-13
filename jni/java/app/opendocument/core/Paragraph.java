package app.opendocument.core;

/** Paragraph element. Mirrors {@code odr::Paragraph}. */
public final class Paragraph extends Element {
  Paragraph(long handle, Object owner) {
    super(handle, owner);
  }

  public ParagraphStyle style() {
    return styleNative(handle());
  }

  /**
   * States the non-null fields of {@code style} on the paragraph and leaves the rest. Only {@code
   * textAlign} is written; any other field is refused.
   */
  public void setStyle(ParagraphStyle style) {
    setStyleNative(handle(), style);
  }

  public TextStyle textStyle() {
    return textStyleNative(handle());
  }

  /** A heading's number in a numbered outline, or empty for any other paragraph. */
  public String marker() {
    return markerNative(handle());
  }

  /** Whether the paragraph is an item of a list. */
  public boolean hasList() {
    return hasListNative(handle());
  }

  /** The list the paragraph is an item of; throws where it is in none. */
  public ParagraphList list() {
    ParagraphList list =
        new ParagraphList(ListType.fromNative(listTypeNative(handle())), listLevelNative(handle()));
    String style = listStyleNative(handle());
    return style.isEmpty() ? list : list.withStyle(style);
  }

  /**
   * Makes the paragraph an item of a list at {@code list}'s level: of the list before it where that
   * has the style, else of the one after, else of a new one. Without a style a neighbour's of the
   * same kind serves, else the document's default for the kind.
   */
  public void setList(ParagraphList list) {
    setListNative(
        handle(), list.type().toNative(), list.level(), list.hasStyle() ? list.style() : "");
  }

  /** Takes the paragraph out of its list; the items after it count on. */
  public void removeList() {
    removeListNative(handle());
  }

  private native ParagraphStyle styleNative(long handle);

  private native boolean hasListNative(long handle);

  private native int listTypeNative(long handle);

  private native int listLevelNative(long handle);

  private native String listStyleNative(long handle);

  private native void setListNative(long handle, int type, int level, String style);

  private native void removeListNative(long handle);

  private native void setStyleNative(long handle, ParagraphStyle style);

  private native TextStyle textStyleNative(long handle);

  private native String markerNative(long handle);
}
