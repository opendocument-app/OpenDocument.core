package app.opendocument.core;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/** A list style and every level of it. Mirrors {@code odr::ListDefinition}. */
public final class ListDefinition {
  private final String style;
  private final String family;
  private final List<ListLevel> levels;
  private final boolean canRestart;
  private final boolean numbersHeadings;
  private final Measure indent;

  ListDefinition(
      String style,
      String family,
      ListLevel[] levels,
      boolean canRestart,
      boolean numbersHeadings,
      Measure indent) {
    this.style = style;
    this.family = family;
    this.levels = Collections.unmodifiableList(Arrays.asList(levels));
    this.canRestart = canRestart;
    this.numbersHeadings = numbersHeadings;
    this.indent = indent;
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

  /** Whether the items of the list are all headings, as docx states them. */
  public boolean numbersHeadings() {
    return numbersHeadings;
  }

  /**
   * What every level is moved in by, as {@link Paragraph#setList} makes the list of an indented
   * paragraph; null where that is not known.
   */
  public Measure indent() {
    return indent;
  }
}
