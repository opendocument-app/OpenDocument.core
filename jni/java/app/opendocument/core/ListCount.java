package app.opendocument.core;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/**
 * How a list item was counted: items naming the same {@link #counter} count together, this one on
 * {@link #level} as {@link #definition} says, below the levels {@link #above}. Mirrors {@code
 * odr::ListCount}.
 */
public final class ListCount {
  private final String counter;
  private final int level;
  private final ListLevel definition;
  private final boolean restarts;
  private final List<ListLevel> above;

  ListCount(String counter, int level, ListLevel definition, boolean restarts, ListLevel[] above) {
    this.counter = counter;
    this.level = level;
    this.definition = definition;
    this.restarts = restarts;
    this.above = Collections.unmodifiableList(Arrays.asList(above));
  }

  public String counter() {
    return counter;
  }

  /** From 0. */
  public int level() {
    return level;
  }

  public ListLevel definition() {
    return definition;
  }

  /** Whether the counter starts again here, at {@code definition().start()}. */
  public boolean restarts() {
    return restarts;
  }

  public List<ListLevel> above() {
    return above;
  }
}
