package app.opendocument.core;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/** A subpath, in user space. Mirrors {@code odr::PdfSubpath}. */
public final class PdfSubpath {
  public final PdfPoint start;
  public final List<PdfPathSegment> segments;
  public final boolean closed;

  PdfSubpath(PdfPoint start, PdfPathSegment[] segments, boolean closed) {
    this.start = start;
    this.segments = Collections.unmodifiableList(Arrays.asList(segments));
    this.closed = closed;
  }

  @Override
  public boolean equals(Object other) {
    return other instanceof PdfSubpath subpath
        && start.equals(subpath.start)
        && segments.equals(subpath.segments)
        && closed == subpath.closed;
  }

  @Override
  public int hashCode() {
    return java.util.Objects.hash(start, segments, closed);
  }
}
