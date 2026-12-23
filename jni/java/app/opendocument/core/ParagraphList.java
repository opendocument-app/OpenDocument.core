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
  private final Measure indent;

  public ParagraphList(ListType type, int level) {
    this(type, level, "", null);
  }

  private ParagraphList(ListType type, int level, String style, Measure indent) {
    if (level < 0) {
      throw new IllegalArgumentException("level " + level);
    }
    this.type = Objects.requireNonNull(type);
    this.level = level;
    this.style = Objects.requireNonNull(style);
    this.indent = indent;
  }

  /** A copy in the list style {@code style}: an ODF list style's name or a docx {@code w:numId}. */
  public ParagraphList withStyle(String style) {
    return new ParagraphList(type, level, style, indent);
  }

  /**
   * A copy that moves every level in by {@code indent}, a length in a fixed unit, where a new list
   * is made for it. Text documents and odp only.
   */
  public ParagraphList withIndent(Measure indent) {
    return new ParagraphList(type, level, style, Objects.requireNonNull(indent));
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

  /** What {@link #withIndent} stated, else null; {@link Paragraph#list} never states it. */
  public Measure indent() {
    return indent;
  }

  @Override
  public boolean equals(Object other) {
    return other instanceof ParagraphList list
        && type == list.type
        && level == list.level
        && style.equals(list.style)
        && Objects.equals(indent, list.indent);
  }

  @Override
  public int hashCode() {
    return Objects.hash(type, level, style, indent);
  }
}
