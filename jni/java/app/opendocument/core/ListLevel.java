package app.opendocument.core;

import java.util.Objects;

/**
 * One level of a list style. In {@link #label} {@code %N}, or {@code \u0001} and a character of
 * code N, stands for the counter of level N. Mirrors {@code odr::ListLevel}.
 */
public final class ListLevel {
  private final ListNumberFormat format;
  private final String label;
  private final int start;

  ListLevel(int format, String label, int start) {
    this.format = ListNumberFormat.fromNative(format);
    this.label = label;
    this.start = start;
  }

  public ListNumberFormat format() {
    return format;
  }

  public String label() {
    return label;
  }

  /** The number the first item on this level counts as. */
  public int start() {
    return start;
  }

  @Override
  public boolean equals(Object other) {
    return other instanceof ListLevel level
        && format == level.format
        && label.equals(level.label)
        && start == level.start;
  }

  @Override
  public int hashCode() {
    return Objects.hash(format, label, start);
  }
}
