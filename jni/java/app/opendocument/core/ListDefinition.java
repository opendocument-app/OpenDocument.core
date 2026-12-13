package app.opendocument.core;

import java.util.List;

/** A list style and every level of it. Mirrors {@code odr::ListDefinition}. */
public final class ListDefinition {
  private final String style;
  private final String family;
  private final List<ListLevel> levels;
  private final boolean canRestart;

  ListDefinition(String style, String family, ListLevel[] levels, boolean canRestart) {
    this.style = style;
    this.family = family;
    this.levels = List.of(levels);
    this.canRestart = canRestart;
  }

  /** An ODF list style's name, a docx {@code w:numId} or a pptx text body. */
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

  /**
   * Whether an item of the list can start its numbering again, as {@link
   * Paragraph#setListStart} does; a pptx list cannot.
   */
  public boolean canRestart() {
    return canRestart;
  }
}
