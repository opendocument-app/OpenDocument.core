package app.opendocument.core;

import java.util.List;

/**
 * A decoded document. Mirrors {@code odr::Document}. What only one {@link DocumentType} answers
 * is on its handle: {@link #asSpreadsheet}, {@link #asPresentation}, {@link #asDrawing} and {@link
 * #asTextDocument}.
 */
public class Document extends NativeResource {
  Document(long handle) {
    super(handle, null, Document::destroy);
  }

  /** Throws {@link OdrException} with {@code wrong_document_type} for another type. */
  public TextDocument asTextDocument() {
    return new TextDocument(asTextDocumentNative(handle()));
  }

  /** Throws {@link OdrException} with {@code wrong_document_type} for another type. */
  public Spreadsheet asSpreadsheet() {
    return new Spreadsheet(asSpreadsheetNative(handle()));
  }

  /** Throws {@link OdrException} with {@code wrong_document_type} for another type. */
  public Presentation asPresentation() {
    return new Presentation(asPresentationNative(handle()));
  }

  /** Throws {@link OdrException} with {@code wrong_document_type} for another type. */
  public Drawing asDrawing() {
    return new Drawing(asDrawingNative(handle()));
  }

  public boolean isEditable() {
    return isEditableNative(handle());
  }

  public boolean isSavable() {
    return isSavable(false);
  }

  public boolean isSavable(boolean encrypted) {
    return isSavableNative(handle(), encrypted);
  }

  /**
   * Lets a document that was decrypted be saved without a password, which writes its content in the
   * clear.
   */
  public void removePassword() {
    removePasswordNative(handle());
  }

  public void save(String path) {
    saveNative(handle(), path);
  }

  /**
   * Encrypts the file.
   *
   * @throws OdrException for a password that is empty or holds a NUL
   */
  public void save(String path, String password) {
    saveEncryptedNative(handle(), path, password);
  }

  /** The saved document as bytes. */
  public byte[] saveToMemory() {
    return saveToMemoryNative(handle());
  }

  public byte[] saveToMemory(String password) {
    return saveToMemoryEncryptedNative(handle(), password);
  }

  public FileType fileType() {
    return FileType.fromNative(fileTypeNative(handle()));
  }

  public DocumentType documentType() {
    return DocumentType.fromNative(documentTypeNative(handle()));
  }

  /** The language the document states for its content, as a BCP 47 tag, or null. */
  public String locale() {
    return localeNative(handle());
  }

  /** Root of the element tree, or {@code null} if absent; retains this document. */
  public Element rootElement() {
    long h = rootElementNative(handle());
    return h == 0 ? null : new Element(h, this);
  }

  public Filesystem asFilesystem() {
    return new Filesystem(asFilesystemNative(handle()), this);
  }

  /** Applies the operations our browser-side editor produces. */
  public void edit(String diff) {
    editNative(handle(), diff);
  }

  /**
   * Applies what it can of operations that {@link #edit(String)} refuses, and answers the ones it
   * left out. It skips a refused operation that only sets a property or a cell, and leaves out all
   * that follow any other.
   */
  public List<RefusedEdit> editFitting(String operations) {
    return List.of(editFittingNative(handle(), operations));
  }

  /**
   * Recalculates stale formulas and stores their results; save does this after edits. Empty for a
   * document that is no spreadsheet.
   */
  public Recalculation recalculate() {
    return Recalculation.fromNative(recalculateNative(handle()));
  }

  /** The element {@link Element#identifier()} handed out, or {@code null}. */
  public Element elementById(long identifier) {
    long h = elementByIdNative(handle(), identifier);
    return h == 0 ? null : new Element(h, this);
  }

  /**
   * Removes an element and its subtree; its identifier stays taken. A sheet or a slide goes with
   * what the format keeps for it; a reference to a removed sheet becomes {@code #REF!}, and the
   * last sheet of a workbook is refused.
   *
   * <p>The structural edits below all throw where the engine cannot write, and
   * for an element of another document.
   */
  public void remove(Element element) {
    try {
      removeNative(handle(), element.handle());
    } finally {
      element.keepAlive();
    }
  }

  /** A run before another, in the same parent, so it takes the same style. */
  public Text insertTextBefore(Text anchor, String text) {
    try {
      return new Text(insertTextBeforeNative(handle(), anchor.handle(), text), this);
    } finally {
      anchor.keepAlive();
    }
  }

  /** A run after another, in the same parent. */
  public Text insertTextAfter(Text anchor, String text) {
    try {
      return new Text(insertTextAfterNative(handle(), anchor.handle(), text), this);
    } finally {
      anchor.keepAlive();
    }
  }

  /** A run as the last child of an element. */
  public Text appendText(Element parent, String text) {
    try {
      return new Text(appendTextNative(handle(), parent.handle(), text), this);
    } finally {
      parent.keepAlive();
    }
  }

  /**
   * A picture frame before a run, as a character: the bytes of a PNG, JPEG or GIF image of {@code
   * mediaType}, and a size in a fixed unit.
   */
  public Frame insertImageBefore(
      Text anchor, byte[] data, String mediaType, Measure width, Measure height) {
    try {
      return new Frame(
          insertImageNative(handle(), anchor.handle(), false, data, mediaType, width, height),
          this);
    } finally {
      anchor.keepAlive();
    }
  }

  /** A picture frame after a run, as {@link #insertImageBefore}. */
  public Frame insertImageAfter(
      Text anchor, byte[] data, String mediaType, Measure width, Measure height) {
    try {
      return new Frame(
          insertImageNative(handle(), anchor.handle(), true, data, mediaType, width, height),
          this);
    } finally {
      anchor.keepAlive();
    }
  }

  /** A picture frame as the last child of a paragraph, as {@link #insertImageBefore}. */
  public Frame appendImage(
      Paragraph paragraph, byte[] data, String mediaType, Measure width, Measure height) {
    try {
      return new Frame(
          appendImageNative(handle(), paragraph.handle(), data, mediaType, width, height), this);
    } finally {
      paragraph.keepAlive();
    }
  }

  /**
   * A freehand stroke over the text, anchored to a paragraph: {@code points} is x0, y0, x1, y1, ...
   * in points from the top left of its text area, y down. The color is opaque, the width in a fixed
   * unit.
   */
  public Frame insertStroke(Paragraph paragraph, double[] points, Color color, Measure width) {
    try {
      return new Frame(
          insertStrokeNative(handle(), paragraph.handle(), points, color, width), this);
    } finally {
      paragraph.keepAlive();
    }
  }

  /** A comment before a run: an author, an ISO 8601 date and one paragraph of text. */
  public Annotation insertAnnotationBefore(Text anchor, String author, String date, String text) {
    try {
      return new Annotation(
          insertAnnotationNative(handle(), anchor.handle(), false, author, date, text), this);
    } finally {
      anchor.keepAlive();
    }
  }

  /** A comment after a run, as {@link #insertAnnotationBefore}. */
  public Annotation insertAnnotationAfter(Text anchor, String author, String date, String text) {
    try {
      return new Annotation(
          insertAnnotationNative(handle(), anchor.handle(), true, author, date, text), this);
    } finally {
      anchor.keepAlive();
    }
  }

  /** A comment as the last child of a paragraph, as {@link #insertAnnotationBefore}. */
  public Annotation appendAnnotation(
      Paragraph paragraph, String author, String date, String text) {
    try {
      return new Annotation(
          appendAnnotationNative(handle(), paragraph.handle(), author, date, text), this);
    } finally {
      paragraph.keepAlive();
    }
  }

  /** Splits before every child of the paragraph. */
  public Paragraph splitParagraph(Paragraph paragraph) {
    return splitParagraph(paragraph, null);
  }

  /**
   * Splits a paragraph after {@code after}, one of its descendants, into a new
   * paragraph of the same style. A {@code null} {@code after} moves every child.
   */
  public Paragraph splitParagraph(Paragraph paragraph, Element after) {
    try {
      long handle =
          splitParagraphNative(
              handle(), paragraph.handle(), after == null ? 0 : after.handle());
      return new Paragraph(handle, this);
    } finally {
      paragraph.keepAlive();
      if (after != null) {
        after.keepAlive();
      }
    }
  }

  /** Takes the children of the paragraph after this one, which then goes. */
  public void mergeParagraphWithNext(Paragraph paragraph) {
    try {
      mergeParagraphWithNextNative(handle(), paragraph.handle());
    } finally {
      paragraph.keepAlive();
    }
  }

  /** An empty paragraph after this one, of the same style. */
  public Paragraph insertParagraphAfter(Paragraph paragraph) {
    try {
      return new Paragraph(insertParagraphAfterNative(handle(), paragraph.handle()), this);
    } finally {
      paragraph.keepAlive();
    }
  }

  /**
   * A table before a paragraph of the body, as wide as the text, with plain borders and an empty
   * paragraph in each cell.
   */
  public Table insertTableBefore(Paragraph paragraph, int rows, int columns) {
    try {
      return new Table(
          insertTableBeforeNative(handle(), paragraph.handle(), rows, columns), this);
    } finally {
      paragraph.keepAlive();
    }
  }

  private static native void destroy(long handle);

  private native long asTextDocumentNative(long handle);

  private native long asSpreadsheetNative(long handle);

  private native long asPresentationNative(long handle);

  private native long asDrawingNative(long handle);

  private native int[] recalculateNative(long handle);

  private native void editNative(long handle, String diff);

  private native RefusedEdit[] editFittingNative(long handle, String operations);

  private native boolean isEditableNative(long handle);

  private native boolean isSavableNative(long handle, boolean encrypted);

  private native void removePasswordNative(long handle);

  private native void saveNative(long handle, String path);

  private native void saveEncryptedNative(long handle, String path, String password);

  private native byte[] saveToMemoryNative(long handle);

  private native byte[] saveToMemoryEncryptedNative(long handle, String password);

  private native int fileTypeNative(long handle);

  private native int documentTypeNative(long handle);

  private native String localeNative(long handle);

  private native long rootElementNative(long handle);

  private native long asFilesystemNative(long handle);

  private native long elementByIdNative(long handle, long identifier);

  private native void removeNative(long handle, long elementHandle);

  private native long insertTextBeforeNative(long handle, long anchorHandle, String text);

  private native long insertTextAfterNative(long handle, long anchorHandle, String text);

  private native long appendTextNative(long handle, long parentHandle, String text);

  private native long insertImageNative(
      long handle,
      long anchorHandle,
      boolean after,
      byte[] data,
      String mediaType,
      Measure width,
      Measure height);

  private native long appendImageNative(
      long handle,
      long paragraphHandle,
      byte[] data,
      String mediaType,
      Measure width,
      Measure height);

  private native long insertStrokeNative(
      long handle, long paragraphHandle, double[] points, Color color, Measure width);

  private native long insertAnnotationNative(
      long handle, long anchorHandle, boolean after, String author, String date, String text);

  private native long appendAnnotationNative(
      long handle, long paragraphHandle, String author, String date, String text);

  private native long splitParagraphNative(long handle, long paragraphHandle, long afterHandle);

  private native void mergeParagraphWithNextNative(long handle, long paragraphHandle);

  private native long insertParagraphAfterNative(long handle, long paragraphHandle);

  private native long insertTableBeforeNative(
      long handle, long paragraphHandle, int rows, int columns);
}
