package app.opendocument.core;

/** Mirrors {@code odr::HtmlFontFace}: one face of a family, in a file or at a url. */
public final class HtmlFontFace {
  private final String family;
  private final String location;
  private final boolean url;
  private final FontWeight weight;
  private final FontStyle style;

  private HtmlFontFace(
      String family, String location, boolean url, FontWeight weight, FontStyle style) {
    this.family = family;
    this.location = location;
    this.url = url;
    this.weight = weight;
    this.style = style;
  }

  /** A face read from {@code path} and written into the page or next to it. */
  public static HtmlFontFace file(String family, String path, FontWeight weight, FontStyle style) {
    return new HtmlFontFace(family, path, false, weight, style);
  }

  /** A face the page loads from {@code url} itself. */
  public static HtmlFontFace url(String family, String url, FontWeight weight, FontStyle style) {
    return new HtmlFontFace(family, url, true, weight, style);
  }

  public String family() {
    return family;
  }

  public FontWeight weight() {
    return weight;
  }

  public FontStyle style() {
    return style;
  }

  /** The path or url, as {@link #isUrl()} says. */
  public String location() {
    return location;
  }

  public boolean isUrl() {
    return url;
  }
}
