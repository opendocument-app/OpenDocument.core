package app.opendocument.core;

import java.util.Arrays;
import java.util.List;

/**
 * Mirrors {@code odr::HtmlFontSource}: where the fonts a document names come from. {@link
 * HtmlConfig#fontSources} asks them in order.
 */
public final class HtmlFontSource {
  /** Constant order must match the C++ declaration. */
  public enum Type {
    DOCUMENT,
    DIRECTORY,
    FACES,
    SYSTEM
  }

  private final Type type;
  private final String path;
  private final HtmlFontFace[] faces;

  private HtmlFontSource(Type type, String path, HtmlFontFace[] faces) {
    this.type = type;
    this.path = path;
    this.faces = faces;
  }

  /** The fonts the document embeds. */
  public static HtmlFontSource document() {
    return new HtmlFontSource(Type.DOCUMENT, null, null);
  }

  /** The font files under {@code path}, by the family each names. */
  public static HtmlFontSource directory(String path) {
    return new HtmlFontSource(Type.DIRECTORY, path, null);
  }

  /** Faces the host names one by one, such as ones it downloaded. */
  public static HtmlFontSource faces(HtmlFontFace... faces) {
    return new HtmlFontSource(Type.FACES, null, faces.clone());
  }

  /** The fonts installed where the page is shown. */
  public static HtmlFontSource system() {
    return new HtmlFontSource(Type.SYSTEM, null, null);
  }

  public Type type() {
    return type;
  }

  /** @throws IllegalStateException unless this is a directory source */
  public String path() {
    if (type != Type.DIRECTORY) {
      throw new IllegalStateException("not a directory source");
    }
    return path;
  }

  /** @throws IllegalStateException unless this is a faces source */
  public List<HtmlFontFace> faces() {
    if (type != Type.FACES) {
      throw new IllegalStateException("not a faces source");
    }
    return Arrays.asList(faces.clone());
  }
}
