package app.opendocument.core;

/**
 * A transformation matrix {@code [a b c d e f]}, mapping a point {@code (x, y)} to {@code (a x + c
 * y + e, b x + d y + f)}. Mirrors {@code odr::PdfMatrix}.
 */
public final class PdfMatrix {
  public final double a;
  public final double b;
  public final double c;
  public final double d;
  public final double e;
  public final double f;

  PdfMatrix(double a, double b, double c, double d, double e, double f) {
    this.a = a;
    this.b = b;
    this.c = c;
    this.d = d;
    this.e = e;
    this.f = f;
  }

  @Override
  public boolean equals(Object other) {
    return other instanceof PdfMatrix m
        && a == m.a
        && b == m.b
        && c == m.c
        && d == m.d
        && e == m.e
        && f == m.f;
  }

  @Override
  public int hashCode() {
    return java.util.Arrays.hashCode(new double[] {a, b, c, d, e, f});
  }
}
