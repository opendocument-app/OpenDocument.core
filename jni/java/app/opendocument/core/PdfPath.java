package app.opendocument.core;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/** A path one painting operator paints. Mirrors {@code odr::PdfPath}. */
public final class PdfPath extends PdfContent {
  PdfPath(long handle) {
    super(handle);
  }

  public List<PdfSubpath> subpaths() {
    return Collections.unmodifiableList(Arrays.asList(subpathsNative(handle())));
  }

  public boolean fill() {
    return fillNative(handle());
  }

  public boolean stroke() {
    return strokeNative(handle());
  }

  /** The even-odd rule fills, else the nonzero winding number rule. */
  public boolean evenOdd() {
    return evenOddNative(handle());
  }

  /** Whether a pattern fills, which {@link #fillColor} does not describe. */
  public boolean hasFillPattern() {
    return hasFillPatternNative(handle());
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

  /** In user space; 0 is the thinnest line a device draws. */
  public double lineWidth() {
    return lineWidthNative(handle());
  }

  public PdfLineCap lineCap() {
    return PdfLineCap.fromNative(lineCapNative(handle()));
  }

  public PdfLineJoin lineJoin() {
    return PdfLineJoin.fromNative(lineJoinNative(handle()));
  }

  public double miterLimit() {
    return miterLimitNative(handle());
  }

  /** In user space; empty for a solid line. */
  public double[] dashArray() {
    return dashArrayNative(handle());
  }

  public double dashPhase() {
    return dashPhaseNative(handle());
  }

  private native PdfSubpath[] subpathsNative(long handle);

  private native boolean fillNative(long handle);

  private native boolean strokeNative(long handle);

  private native boolean evenOddNative(long handle);

  private native boolean hasFillPatternNative(long handle);

  private native Color fillColorNative(long handle);

  private native Color strokeColorNative(long handle);

  private native double fillAlphaNative(long handle);

  private native double strokeAlphaNative(long handle);

  private native double lineWidthNative(long handle);

  private native int lineCapNative(long handle);

  private native int lineJoinNative(long handle);

  private native double miterLimitNative(long handle);

  private native double[] dashArrayNative(long handle);

  private native double dashPhaseNative(long handle);
}
