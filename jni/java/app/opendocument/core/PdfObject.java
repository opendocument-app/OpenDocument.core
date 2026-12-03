package app.opendocument.core;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/**
 * An object of a pdf, as the parsed file holds it. Mirrors {@code odr::PdfObject}. A reference
 * stays a reference until {@link #resolve}d. Every {@code as…} throws {@link OdrException} with
 * {@code value_not_stated} unless {@link #type} matches.
 */
public final class PdfObject extends NativeResource {
  PdfObject(long handle) {
    super(handle, null, PdfObject::destroy);
  }

  public PdfObjectType type() {
    return PdfObjectType.fromNative(typeNative(handle()));
  }

  public boolean isNull() {
    return isNullNative(handle());
  }

  public boolean asBoolean() {
    return asBooleanNative(handle());
  }

  public long asInteger() {
    return asIntegerNative(handle());
  }

  /** An integer as well. */
  public double asReal() {
    return asRealNative(handle());
  }

  /** The bytes, decrypted. */
  public byte[] asString() {
    return asStringNative(handle());
  }

  public String asName() {
    return asNameNative(handle());
  }

  public PdfObjectReference asReference() {
    return asReferenceNative(handle());
  }

  /** The entries of an array or dictionary. */
  public int size() {
    return sizeNative(handle());
  }

  /** Throws {@link IndexOutOfBoundsException} past the end of the array. */
  public PdfObject at(int index) {
    return atNative(handle(), index);
  }

  /** In sorted order. */
  public List<String> keys() {
    return Collections.unmodifiableList(Arrays.asList(keysNative(handle())));
  }

  public boolean hasKey(String key) {
    return hasKeyNative(handle(), key);
  }

  /** A null object where the dictionary has no {@code key}. */
  public PdfObject get(String key) {
    return getNative(handle(), key);
  }

  /** The object a reference points to; any other object unchanged. */
  public PdfObject resolve() {
    return resolveNative(handle());
  }

  private static native void destroy(long handle);

  private native int typeNative(long handle);

  private native boolean isNullNative(long handle);

  private native boolean asBooleanNative(long handle);

  private native long asIntegerNative(long handle);

  private native double asRealNative(long handle);

  private native byte[] asStringNative(long handle);

  private native String asNameNative(long handle);

  private native PdfObjectReference asReferenceNative(long handle);

  private native int sizeNative(long handle);

  private native PdfObject atNative(long handle, int index);

  private native String[] keysNative(long handle);

  private native boolean hasKeyNative(long handle, String key);

  private native PdfObject getNative(long handle, String key);

  private native PdfObject resolveNative(long handle);
}
