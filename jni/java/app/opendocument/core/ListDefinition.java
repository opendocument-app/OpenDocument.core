package app.opendocument.core;

import java.util.List;

/** A list style and every level of it. Mirrors {@code odr::ListDefinition}. */
public final class ListDefinition {
  private final String style;
  private final String family;
  private final List<ListLevel> levels;

  ListDefinition(String style, String family, ListLevel[] levels) {
    this.style = style;
    this.family = family;
    this.levels = List.of(levels);
  }

  /** An ODF list style's name or a docx {@code w:numId}. */
  public String style() {
    return style;
  }

  /**
   * Where a change of a level's label reaches more lists than those of {@link #style()}: in docx,
   * every {@code w:numId} of one {@code w:abstractNum}; null where it reaches no more.
   */
  public String family() {
    return family;
  }

  /** From level 0. */
  public List<ListLevel> levels() {
    return levels;
  }
}
