package app.opendocument.core;

import java.util.List;

/** A list style and every level of it. Mirrors {@code odr::ListDefinition}. */
public final class ListDefinition {
  private final String style;
  private final List<ListLevel> levels;

  ListDefinition(String style, ListLevel[] levels) {
    this.style = style;
    this.levels = List.of(levels);
  }

  /** An ODF list style's name or a docx {@code w:numId}. */
  public String style() {
    return style;
  }

  /** From level 0. */
  public List<ListLevel> levels() {
    return levels;
  }
}
