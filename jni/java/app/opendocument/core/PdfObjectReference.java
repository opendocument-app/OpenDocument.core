package app.opendocument.core;

import java.util.Locale;

/** An indirect object's number and generation. Mirrors {@code odr::PdfObjectReference}. */
public final class PdfObjectReference implements Comparable<PdfObjectReference> {
  /** An unsigned 32-bit number. */
  public final long id;

  /** An unsigned 16-bit number. */
  public final int generation;

  public PdfObjectReference(long id, int generation) {
    if (id < 0 || id > 0xffffffffL || generation < 0 || generation > 0xffff) {
      throw new IllegalArgumentException("not a pdf object reference");
    }
    this.id = id;
    this.generation = generation;
  }

  public PdfObjectReference(long id) {
    this(id, 0);
  }

  @Override
  public int compareTo(PdfObjectReference other) {
    int result = Long.compare(id, other.id);
    return result != 0 ? result : Integer.compare(generation, other.generation);
  }

  @Override
  public boolean equals(Object other) {
    return other instanceof PdfObjectReference reference
        && id == reference.id
        && generation == reference.generation;
  }

  @Override
  public int hashCode() {
    return Long.hashCode(id) * 31 + generation;
  }

  /** {@code 12 0 R}, as a file writes it. */
  @Override
  public String toString() {
    return String.format(Locale.ROOT, "%d %d R", id, generation);
  }
}
