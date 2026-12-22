package app.opendocument.core;

/** Style of a graphic. Mirrors {@code odr::GraphicStyle}; fields may be {@code null}. */
public final class GraphicStyle {
  public final Measure strokeWidth;
  public final Color strokeColor;
  public final LineCap strokeCap;
  public final Color fillColor;
  public final VerticalAlign verticalAlign;
  public final TextWrap textWrap;
  public final HorizontalAlign horizontalPosition;
  /** Paints over {@link #fillColor}. */
  public final GradientFill fillGradient;
  public final HatchFill fillHatch;
  public final BitmapFill fillBitmap;
  /** {@code null} where the shape casts none. */
  public final Shadow shadow;

  GraphicStyle(
      Measure strokeWidth,
      Color strokeColor,
      int strokeCap,
      Color fillColor,
      int verticalAlign,
      int textWrap,
      int horizontalPosition,
      GradientFill fillGradient,
      HatchFill fillHatch,
      BitmapFill fillBitmap,
      Shadow shadow) {
    this.strokeWidth = strokeWidth;
    this.strokeColor = strokeColor;
    this.strokeCap = LineCap.fromNative(strokeCap);
    this.fillColor = fillColor;
    this.verticalAlign = VerticalAlign.fromNative(verticalAlign);
    this.textWrap = TextWrap.fromNative(textWrap);
    this.horizontalPosition = HorizontalAlign.fromNative(horizontalPosition);
    this.fillGradient = fillGradient;
    this.fillHatch = fillHatch;
    this.fillBitmap = fillBitmap;
    this.shadow = shadow;
  }
}
