package app.opendocument.core;

import java.util.NoSuchElementException;
import java.util.Objects;

/**
 * Where a paragraph sits in a list: the kind, the level counted from 0, and the list style that
 * numbers it. Mirrors {@code odr::ParagraphList}.
 */
public final class ParagraphList {
  private final ListType type;
  private final int level;
  private final String style;

  public ParagraphList(ListType type, int level) {
    this(type, level, "");
  }

  private ParagraphList(ListType type, int level, String style) {
    if (level < 0) {
      throw new IllegalArgumentException("level " + level);
    }
    this.type = Objects.requireNonNull(type);
    this.level = level;
    this.style = Objects.requireNonNull(style);
  }

  /** A copy in the list style {@code style}: an ODF list style's name or a docx {@code w:numId}. */
  public ParagraphList withStyle(String style) {
    return new ParagraphList(type, level, style);
  }

  public ListType type() {
    return type;
  }

  public int level() {
    return level;
  }

  public boolean hasStyle() {
    return !style.isEmpty();
  }

  /** @throws NoSuchElementException where no style is stated */
  public String style() {
    if (style.isEmpty()) {
      throw new NoSuchElementException("no list style is stated");
    }
    return style;
  }

  @Override
  public boolean equals(Object other) {
    return other instanceof ParagraphList list
        && type == list.type
        && level == list.level
        && style.equals(list.style);
  }

  @Override
  public int hashCode() {
    return Objects.hash(type, level, style);
  }
}
