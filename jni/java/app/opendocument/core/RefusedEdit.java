package app.opendocument.core;

/**
 * An operation that {@link Document#editFitting(String)} left out. Mirrors {@code
 * odr::RefusedEdit}.
 */
public final class RefusedEdit {
  private final int index;
  private final String op;
  private final String message;

  RefusedEdit(int index, String op, String message) {
    this.index = index;
    this.op = op;
    this.message = message;
  }

  /** Its place among the operations. */
  public int index() {
    return index;
  }

  /** Its name, such as {@code setCell}; empty where it states none. */
  public String op() {
    return op;
  }

  /** Why, in English, for a log. */
  public String message() {
    return message;
  }
}
