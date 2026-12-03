package app.opendocument.core;

/** A point in user space. Mirrors {@code odr::PdfPoint}. */
public final class PdfPoint {
  public final double x;
  public final double y;

  PdfPoint(double x, double y) {
    this.x = x;
    this.y = y;
  }

  @Override
  public boolean equals(Object other) {
    return other instanceof PdfPoint point && x == point.x && y == point.y;
  }

  @Override
  public int hashCode() {
    return Double.hashCode(x) * 31 + Double.hashCode(y);
  }
}
