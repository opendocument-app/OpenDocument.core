package app.opendocument.core;

/**
 * The size of a page as shown, in points. Mirrors {@code odr::HtmlPageSize}.
 *
 * @see HtmlView#pageSize()
 */
public final class HtmlPageSize {
  public final double width;
  public final double height;

  public HtmlPageSize(double width, double height) {
    this.width = width;
    this.height = height;
  }

  @Override
  public String toString() {
    return "HtmlPageSize(width=" + width + ", height=" + height + ")";
  }
}
