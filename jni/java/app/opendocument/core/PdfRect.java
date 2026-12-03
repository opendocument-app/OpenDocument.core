package app.opendocument.core;

/**
 * A rectangle in user space, its corners normalized so that {@code x1 <= x2} and {@code y1 <= y2}.
 * Mirrors {@code odr::PdfRect}.
 */
public final class PdfRect {
  public final double x1;
  public final double y1;
  public final double x2;
  public final double y2;

  PdfRect(double x1, double y1, double x2, double y2) {
    this.x1 = x1;
    this.y1 = y1;
    this.x2 = x2;
    this.y2 = y2;
  }

  public double width() {
    return x2 - x1;
  }

  public double height() {
    return y2 - y1;
  }

  @Override
  public boolean equals(Object other) {
    return other instanceof PdfRect rect
        && x1 == rect.x1
        && y1 == rect.y1
        && x2 == rect.x2
        && y2 == rect.y2;
  }

  @Override
  public int hashCode() {
    return java.util.Arrays.hashCode(new double[] {x1, y1, x2, y2});
  }
}
