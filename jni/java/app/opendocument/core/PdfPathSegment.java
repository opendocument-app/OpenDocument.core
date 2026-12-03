package app.opendocument.core;

import java.util.Objects;

/** One segment of a subpath, in user space. Mirrors {@code odr::PdfPathSegment}. */
public final class PdfPathSegment {
  public final PdfPathSegmentType type;

  /** A cubic's first control point. */
  public final PdfPoint control1;

  /** A cubic's second control point. */
  public final PdfPoint control2;

  public final PdfPoint end;

  PdfPathSegment(int type, PdfPoint control1, PdfPoint control2, PdfPoint end) {
    this.type = PdfPathSegmentType.fromNative(type);
    this.control1 = control1;
    this.control2 = control2;
    this.end = end;
  }

  @Override
  public boolean equals(Object other) {
    return other instanceof PdfPathSegment segment
        && type == segment.type
        && control1.equals(segment.control1)
        && control2.equals(segment.control2)
        && end.equals(segment.end);
  }

  @Override
  public int hashCode() {
    return Objects.hash(type, control1, control2, end);
  }
}
