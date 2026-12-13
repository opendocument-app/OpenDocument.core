package app.opendocument.core;

import java.util.List;

/** Table element. Mirrors {@code odr::Table}. */
public final class Table extends Element {
  Table(long handle, Object owner) {
    super(handle, owner);
  }

  public TableRow firstRow() {
    long h = firstRowNative(handle());
    return h == 0 ? null : new TableRow(h, owner());
  }

  public TableColumn firstColumn() {
    long h = firstColumnNative(handle());
    return h == 0 ? null : new TableColumn(h, owner());
  }

  public List<Element> columns() {
    return wrapAll(columnsNative(handle()));
  }

  public List<Element> rows() {
    return wrapAll(rowsNative(handle()));
  }

  public TableDimensions dimensions() {
    return dimensionsNative(handle());
  }

  public TableStyle style() {
    return styleNative(handle());
  }

  /**
   * Inserts {@code count} rows at {@code row}, each with an empty paragraph per cell. A merge the
   * new rows fall into grows over them.
   */
  public void insertRows(int row, int count) {
    insertRowsNative(handle(), row, count);
  }

  /** Removes {@code count} rows from {@code row} on; a merge that starts above them shrinks. */
  public void deleteRows(int row, int count) {
    deleteRowsNative(handle(), row, count);
  }

  /** {@link #insertRows} for columns, each as wide as the column there. */
  public void insertColumns(int column, int count) {
    insertColumnsNative(handle(), column, count);
  }

  /** {@link #deleteRows} for columns. */
  public void deleteColumns(int column, int count) {
    deleteColumnsNative(handle(), column, count);
  }

  private native long firstRowNative(long handle);

  private native long firstColumnNative(long handle);

  private native long[] columnsNative(long handle);

  private native long[] rowsNative(long handle);

  private native TableDimensions dimensionsNative(long handle);

  private native TableStyle styleNative(long handle);

  private native void insertRowsNative(long handle, int row, int count);

  private native void deleteRowsNative(long handle, int row, int count);

  private native void insertColumnsNative(long handle, int column, int count);

  private native void deleteColumnsNative(long handle, int column, int count);
}
