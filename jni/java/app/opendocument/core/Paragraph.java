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
   * textAlign}, {@code margin.left} and {@code textIndent}, lengths in a fixed unit, are written;
   * any other field is refused.
   */
  public void setStyle(ParagraphStyle style) {
    setStyleNative(handle(), style);
  }

  /**
   * Takes away the left indent the paragraph states itself, for that of its style or list level to
   * show.
   */
  public void removeIndent() {
    removeIndentNative(handle());
  }

  /** As {@link #removeIndent}, for the first line's. */
  public void removeTextIndent() {
    removeTextIndentNative(handle());
  }

  public TextStyle textStyle() {
    return textStyleNative(handle());
  }

  /** A heading's number in a numbered outline, or empty for any other paragraph. */
  public String marker() {
    return markerNative(handle());
  }

  /** The list the paragraph is an item of; null where it is in none. */
  public ParagraphList list() {
    if (!hasListNative(handle())) {
      return null;
    }
    ParagraphList list =
        new ParagraphList(ListType.fromNative(listTypeNative(handle())), listLevelNative(handle()));
    String style = listStyleNative(handle());
    return style.isEmpty() ? list : list.withStyle(style);
  }

  /**
   * Makes the paragraph an item of a list at {@code list}'s level: of the list before it where that
   * has the style, else of the one after, else of a new one. Without a style a neighbour's of the
   * same kind serves, else the document's default for the kind. Indents the paragraph states itself
   * stay and win over the level's in a text document.
   */
  public void setList(ParagraphList list) {
    setListNative(
        handle(),
        list.type().toNative(),
        list.level(),
        list.hasStyle() ? list.style() : "",
        list.indent());
  }

  /** Takes the paragraph out of its list; the items after it count on. */
  public void removeList() {
    removeListNative(handle());
  }

  /**
   * The number the paragraph's item starts its list's numbering at: the first item of a list that
   * continues no other, and one given a start; null where it counts on. Throws where it is in no
   * list.
   */
  public Integer listStart() {
    int start = listStartNative(handle());
    return start < 0 ? null : start;
  }

  /**
   * Starts the numbering again at {@code start}, from 1, at the paragraph's item, or lets it count on
   * where null; on the first item of a list, null continues the nearest numbered list before it. A
   * nested item, a bulleted level and a paragraph in no list are refused.
   */
  public void setListStart(Integer start) {
    // a negative start reaches the core as 0, which it refuses
    setListStartNative(handle(), start == null ? -1 : Math.max(start, 0));
  }

  /** How the paragraph's level of its list marks its items. Throws where it is in no list. */
  public ListLabel listLabel() {
    return ListLabel.fromNative(listFormatNative(handle()), listBulletNative(handle()));
  }

  /**
   * Marks the items at the paragraph's level, in every list of its list's style, with {@code
   * label}: another number format for a numbered level, another glyph for a bulleted one. Switching
   * between the two is {@link #setList}'s and is refused.
   */
  public void setListLabel(ListLabel label) {
    setListLabelNative(
        handle(),
        label.isBulleted() ? ListNumberFormat.BULLET.toNative() : label.numberFormat().toNative(),
        label.isBulleted() ? label.bullet() : "");
  }

  private native ParagraphStyle styleNative(long handle);

  private native int listFormatNative(long handle);

  private native String listBulletNative(long handle);

  private native void setListLabelNative(long handle, int format, String bullet);

  private native int listStartNative(long handle);

  private native void setListStartNative(long handle, int start);

  private native boolean hasListNative(long handle);

  private native int listTypeNative(long handle);

  private native int listLevelNative(long handle);

  private native String listStyleNative(long handle);

  private native void setListNative(
      long handle, int type, int level, String style, Measure indent);

  private native void removeListNative(long handle);

  private native void setStyleNative(long handle, ParagraphStyle style);

  private native void removeIndentNative(long handle);

  private native void removeTextIndentNative(long handle);

  private native TextStyle textStyleNative(long handle);

  private native String markerNative(long handle);
}
