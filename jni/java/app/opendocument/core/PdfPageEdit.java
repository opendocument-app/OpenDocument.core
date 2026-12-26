package app.opendocument.core;

import java.util.Objects;

/** A page for {@link Odr#writePdf} to write. Mirrors {@code odr::PdfPageEdit}. */
public final class PdfPageEdit {
  private final PdfPage page;
  private final int rotation;

  private PdfPageEdit(PdfPage page, int rotation) {
    this.page = page;
    this.rotation = rotation;
  }

  public static PdfPageEdit of(PdfPage page) {
    return new PdfPageEdit(Objects.requireNonNull(page), 0);
  }

  /** In the size and rotation of the page before it, or of the first that is not blank. */
  public static PdfPageEdit blank() {
    return new PdfPageEdit(null, 0);
  }

  /** Turned clockwise by {@code degrees} more, a multiple of 90. */
  public PdfPageEdit rotated(int degrees) {
    return new PdfPageEdit(page, (rotation + degrees % 360) % 360);
  }

  /** {@code null} for a blank page. */
  public PdfPage page() {
    return page;
  }

  /** What is added to the rotation of the page, less than a full turn. */
  public int rotation() {
    return rotation;
  }
}
