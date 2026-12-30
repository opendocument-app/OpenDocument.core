package app.opendocument.core;

/**
 * Edits what a service renders, one transaction at a time. Mirrors {@code odr::HtmlEditSession}.
 * Obtained via {@link HtmlService#editSession}, whose service may be closed before it.
 *
 * <p>Not safe beside a render of the same service: the caller serialises the two.
 */
public final class HtmlEditSession extends NativeResource {
  HtmlEditSession(long handle) {
    super(handle, null, HtmlEditSession::destroy);
  }

  /**
   * Applies what {@code odr.onTransaction} reported, rolling back reversible edits on failure.
   * A failed rollback invalidates the session; reload the document.
   *
   * @return what it did as JSON, with the {@code revision} for the page's {@code ack}
   * @throws OdrException.EditConflict if it cannot run after what was applied since its base
   * @throws OdrException.EditRollbackFailed if the rollback failed, and on every later call
   */
  public String apply(String transaction) {
    return applyNative(handle(), transaction);
  }

  /** The transactions applied so far. */
  public long revision() {
    return revisionNative(handle());
  }

  private static native void destroy(long handle);

  private native String applyNative(long handle, String transaction);

  private native long revisionNative(long handle);
}
