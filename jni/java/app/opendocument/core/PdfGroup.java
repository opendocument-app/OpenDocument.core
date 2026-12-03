package app.opendocument.core;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/** A transparency group, painted as a unit. Mirrors {@code odr::PdfGroup}. */
public final class PdfGroup extends PdfContent {
  PdfGroup(long handle) {
    super(handle);
  }

  public List<PdfContent> content() {
    return Collections.unmodifiableList(Arrays.asList(contentNative(handle())));
  }

  public double alpha() {
    return alphaNative(handle());
  }

  private native PdfContent[] contentNative(long handle);

  private native double alphaNative(long handle);
}
