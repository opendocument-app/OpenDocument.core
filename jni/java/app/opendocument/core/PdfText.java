package app.opendocument.core;

/** A run of text one show-text operator paints. Mirrors {@code odr::PdfText}. */
public final class PdfText extends PdfContent {
  PdfText(long handle) {
    super(handle);
  }

  /** Text space to user space, without the font size. */
  public PdfMatrix transform() {
    return transformNative(handle());
  }

  /** {@code null} where the font the run names is not in the resources. */
  public PdfFont font() {
    return fontNative(handle());
  }

  public double size() {
    return sizeNative(handle());
  }

  /** Empty where the file maps the codes to no Unicode. */
  public String text() {
    return textNative(handle());
  }

  /** The advance in text space. */
  public double width() {
    return widthNative(handle());
  }

  public PdfTextRenderingMode renderingMode() {
    return PdfTextRenderingMode.fromNative(renderingModeNative(handle()));
  }

  public Color fillColor() {
    return fillColorNative(handle());
  }

  public Color strokeColor() {
    return strokeColorNative(handle());
  }

  public double fillAlpha() {
    return fillAlphaNative(handle());
  }

  public double strokeAlpha() {
    return strokeAlphaNative(handle());
  }

  private native PdfMatrix transformNative(long handle);

  private native PdfFont fontNative(long handle);

  private native double sizeNative(long handle);

  private native String textNative(long handle);

  private native double widthNative(long handle);

  private native int renderingModeNative(long handle);

  private native Color fillColorNative(long handle);

  private native Color strokeColorNative(long handle);

  private native double fillAlphaNative(long handle);

  private native double strokeAlphaNative(long handle);
}
