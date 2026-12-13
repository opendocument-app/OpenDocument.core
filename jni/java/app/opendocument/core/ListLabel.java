package app.opendocument.core;

import java.util.NoSuchElementException;
import java.util.Objects;

/** How a list level marks its items: a number in a format, or a bullet. Mirrors {@code odr::ListLabel}. */
public final class ListLabel {
  private final ListNumberFormat format;
  private final String bullet;

  private ListLabel(ListNumberFormat format, String bullet) {
    this.format = format;
    this.bullet = bullet;
  }

  /** @throws IllegalArgumentException for {@code NONE} and {@code BULLET} */
  public static ListLabel numbered(ListNumberFormat format) {
    if (format == ListNumberFormat.NONE || format == ListNumberFormat.BULLET) {
      throw new IllegalArgumentException("a numbered label takes a number format");
    }
    return new ListLabel(Objects.requireNonNull(format), "");
  }

  /** @throws IllegalArgumentException for an empty glyph */
  public static ListLabel bulleted(String glyph) {
    if (glyph.isEmpty()) {
      throw new IllegalArgumentException("a bullet takes a glyph");
    }
    return new ListLabel(ListNumberFormat.BULLET, glyph);
  }

  static ListLabel fromNative(int format, String bullet) {
    return new ListLabel(ListNumberFormat.fromNative(format), bullet);
  }

  public boolean isBulleted() {
    return format == ListNumberFormat.BULLET;
  }

  /** @throws NoSuchElementException where bulleted */
  public ListNumberFormat numberFormat() {
    if (isBulleted()) {
      throw new NoSuchElementException("a bullet has no number format");
    }
    return format;
  }

  /** @throws NoSuchElementException where numbered */
  public String bullet() {
    if (!isBulleted()) {
      throw new NoSuchElementException("a number has no bullet");
    }
    return bullet;
  }

  @Override
  public boolean equals(Object other) {
    return other instanceof ListLabel label && format == label.format && bullet.equals(label.bullet);
  }

  @Override
  public int hashCode() {
    return Objects.hash(format, bullet);
  }
}
