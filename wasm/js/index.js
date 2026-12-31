// The ergonomic layer over the embind surface: unwraps `{ok, value | error}`
// envelopes into exceptions and wraps handles in a `Document`. See
// `wasm/AGENTS.md` for why the binding itself does neither.

import createOdrModule from "./odr-core.mjs";

export class OdrError extends Error {
  /// `detail` carries `code` (`odr::ErrorCode`) and, for an unsupported type,
  /// `fileType`.
  constructor(type, message, detail) {
    super(message);
    this.name = type;
    Object.assign(this, detail);
  }
}

function unwrap(envelope) {
  if (envelope.ok) {
    return envelope.value;
  }
  const { type, message, ...detail } = envelope.error;
  throw new OdrError(type, message, detail);
}

// The embind surface behind a `Document`, for its subclasses.
let coreOf;

// Holds a handle into the wasm heap, so it must be closed: JS has no
// destructors and the module cannot know when you are done.
export class Document {
  #core;
  #handle;

  static {
    coreOf = (document) => document.#core;
  }

  constructor(core, handle) {
    this.#core = core;
    this.#handle = handle;
  }

  // Pass this across `postMessage` rather than the object, which does not
  // survive structured cloning.
  get handle() {
    return this.#handle;
  }

  // Each throws `WrongDocumentType` for another type. The handle shares this
  // session: closing either closes both.
  asTextDocument() {
    unwrap(this.#core.asTextDocument(this.#handle));
    return new TextDocument(this.#core, this.#handle);
  }

  asSpreadsheet() {
    unwrap(this.#core.asSpreadsheet(this.#handle));
    return new Spreadsheet(this.#core, this.#handle);
  }

  asPresentation() {
    unwrap(this.#core.asPresentation(this.#handle));
    return new Presentation(this.#core, this.#handle);
  }

  asDrawing() {
    unwrap(this.#core.asDrawing(this.#handle));
    return new Drawing(this.#core, this.#handle);
  }

  get fileType() {
    return unwrap(this.#core.fileType(this.#handle));
  }

  // The name passed to `open`; empty where none was.
  get fileName() {
    return unwrap(this.#core.fileName(this.#handle));
  }

  meta() {
    return JSON.parse(unwrap(this.#core.meta(this.#handle)));
  }

  capabilities() {
    return unwrap(this.#core.capabilities(this.#handle));
  }

  isPasswordEncrypted() {
    return unwrap(this.#core.isPasswordEncrypted(this.#handle));
  }

  // Anything already rendered is discarded, having come from the encrypted file.
  decrypt(password) {
    unwrap(this.#core.decrypt(this.#handle, password));
    return this;
  }

  // The document stays decoded; what was rendered is discarded.
  configure(config = {}) {
    unwrap(this.#core.configure(this.#handle, config));
    return this;
  }

  listViews() {
    return unwrap(this.#core.listViews(this.#handle));
  }

  render(index = 0) {
    return unwrap(this.#core.renderView(this.#handle, index));
  }

  // The text in reading order, for speech or search.
  text() {
    return unwrap(this.#core.text(this.#handle));
  }

  read(path) {
    return unwrap(this.#core.readPath(this.#handle, path));
  }

  // What can be changed in this file, as an `EditableContent`.
  editableContent() {
    return unwrap(this.#core.editableContent(this.#handle));
  }

  // `capabilities()` narrowed to this document.
  isEditable() {
    return unwrap(this.#core.isEditable(this.#handle));
  }

  isSavable(encrypted = false) {
    return unwrap(this.#core.isSavable(this.#handle, encrypted));
  }

  // Lets a decrypted document save without a password, in the clear.
  removePassword() {
    unwrap(this.#core.removePassword(this.#handle));
    return this;
  }

  // The language the document states, as a BCP 47 tag, or null.
  locale() {
    return unwrap(this.#core.locale(this.#handle));
  }

  // Applies what the rendered page's `odr.generateDiff()` collected.
  edit(diff) {
    unwrap(this.#core.edit(this.#handle, diff));
    return this;
  }

  // Applies what it can of a diff `edit` refuses, and answers what it left out.
  editFitting(diff) {
    return unwrap(this.#core.editFitting(this.#handle, diff));
  }

  // Applies one transaction a connected page submitted, rolling back reversible edits on failure,
  // and answers `{revision, ids, ops, inverse}`; see `odr.editing.connect`.
  applyTransaction(transaction) {
    const text =
      typeof transaction === "string"
        ? transaction
        : JSON.stringify(transaction);
    return JSON.parse(unwrap(this.#core.applyTransaction(this.#handle, text)));
  }

  // The transactions `applyTransaction` applied so far.
  editRevision() {
    return unwrap(this.#core.editRevision(this.#handle));
  }

  // Structural edits, by the id the render wrote into the page as
  // `data-odr-id`. Each returns the id of what it created; nothing crosses as
  // a handle. `edit()` above is the same operations as one batch.
  removeElement(id) {
    unwrap(this.#core.removeElement(this.#handle, id));
    return this;
  }

  insertTextBefore(anchorId, text) {
    return unwrap(this.#core.insertTextBefore(this.#handle, anchorId, text));
  }

  insertTextAfter(anchorId, text) {
    return unwrap(this.#core.insertTextAfter(this.#handle, anchorId, text));
  }

  appendText(parentId, text) {
    return unwrap(this.#core.appendText(this.#handle, parentId, text));
  }

  // States `style` - `{bold, italic, underline, strikethrough, highlight,
  // color, size, font, position}`, as the page's `odr.editing.format` takes
  // it - on one run.
  setTextStyle(id, style) {
    unwrap(this.#core.setTextStyle(this.#handle, id, style));
    return this;
  }

  // States `style` - `{align, indent}`, as the page's `odr.editing.format`
  // takes it - on one paragraph.
  setParagraphStyle(id, style) {
    unwrap(this.#core.setParagraphStyle(this.#handle, id, style));
    return this;
  }

  // The list a paragraph is an item of - `{type, level, style}`, as the op
  // `setParagraphList` spells it - or null.
  paragraphList(id) {
    return JSON.parse(unwrap(this.#core.paragraphList(this.#handle, id)));
  }

  // Puts a paragraph into `list` - `{type, level, style}`, the style
  // optional - or out of its list where that is null.
  setParagraphList(id, list) {
    unwrap(this.#core.setParagraphList(this.#handle, id, list));
    return this;
  }

  // How the item a paragraph opens was counted, as `data-odr-count` spells
  // it, or null.
  listItemCount(id) {
    return JSON.parse(unwrap(this.#core.listItemCount(this.#handle, id)));
  }

  // The style and levels of the list a paragraph is an item of, as
  // `data-odr-list` spells them, or null.
  listDefinition(id) {
    return JSON.parse(unwrap(this.#core.listDefinition(this.#handle, id)));
  }

  // The number a paragraph's list item starts the numbering at, or null where
  // it counts on.
  listStart(id) {
    return unwrap(this.#core.listStart(this.#handle, id));
  }

  // Starts the numbering again at `start` at a paragraph's list item, or lets
  // it count on where that is null.
  setListStart(id, start) {
    unwrap(this.#core.setListStart(this.#handle, id, start));
    return this;
  }

  // How a paragraph's level of its list marks its items - `{format}` or
  // `{bullet}`, as the op `setListLabel` spells it.
  listLabel(id) {
    return JSON.parse(unwrap(this.#core.listLabel(this.#handle, id)));
  }

  // Marks the items at a paragraph's level, in every list of its list's
  // style, with `label`.
  setListLabel(id, label) {
    unwrap(this.#core.setListLabel(this.#handle, id, label));
    return this;
  }

  // States `style` - the text keys of `setTextStyle`, and `fill` and
  // `align` - on the cell at a position, as `odr.editing.format` takes it.
  setCellStyle(sheet, column, row, style) {
    unwrap(this.#core.setCellStyle(this.#handle, sheet, column, row, style));
    return this;
  }

  // `setCellStyle` on every cell of a row or a column, also past what the
  // file states.
  setRowStyle(sheet, row, style) {
    unwrap(this.#core.setRowStyle(this.#handle, sheet, row, style));
    return this;
  }

  setColumnStyle(sheet, column, style) {
    unwrap(this.#core.setColumnStyle(this.#handle, sheet, column, style));
    return this;
  }

  insertRows(sheet, row, count) {
    unwrap(this.#core.insertRows(this.#handle, sheet, row, count));
    return this;
  }

  deleteRows(sheet, row, count) {
    unwrap(this.#core.deleteRows(this.#handle, sheet, row, count));
    return this;
  }

  insertColumns(sheet, column, count) {
    unwrap(this.#core.insertColumns(this.#handle, sheet, column, count));
    return this;
  }

  deleteColumns(sheet, column, count) {
    unwrap(this.#core.deleteColumns(this.#handle, sheet, column, count));
    return this;
  }

  recalculate() {
    return unwrap(this.#core.recalculate(this.#handle));
  }

  // `afterId` of 0 splits before every child.
  splitParagraph(paragraphId, afterId = 0) {
    return unwrap(
      this.#core.splitParagraph(this.#handle, paragraphId, afterId),
    );
  }

  mergeParagraphWithNext(paragraphId) {
    unwrap(this.#core.mergeParagraphWithNext(this.#handle, paragraphId));
    return this;
  }

  insertParagraphAfter(paragraphId) {
    return unwrap(this.#core.insertParagraphAfter(this.#handle, paragraphId));
  }

  // Whether this pdf can take annotations.
  isAnnotatable() {
    return unwrap(this.#core.isAnnotatable(this.#handle));
  }

  // What `/P` states, or `null` without an `/Encrypt`.
  permissions() {
    return unwrap(this.#core.permissions(this.#handle));
  }

  // The annotated pdf's bytes; what `odr.annotation.getAnnotations()` collected
  // goes in, and by name the open pdfs whose pages it takes.
  annotate(annotations, sources = {}) {
    const names = Object.keys(sources);
    const handles = names.map((name) => sources[name].#handle);
    return unwrap(
      this.#core.annotate(this.#handle, annotations, names, handles),
    );
  }

  // A new pdf's bytes, of the pages the same payload arranges.
  exportPages(edits, sources = {}) {
    const names = Object.keys(sources);
    const handles = names.map((name) => sources[name].#handle);
    return unwrap(this.#core.exportPages(this.#handle, edits, names, handles));
  }

  // A read-only view of a pdf's pages and objects. It shares this session:
  // closing the document closes the view.
  pdfDocument() {
    unwrap(this.#core.pdfPageCount(this.#handle));
    return new PdfDocument(this.#core, this.#handle);
  }

  // The document's bytes, not the rendered html.
  save(password) {
    return password === undefined
      ? unwrap(this.#core.save(this.#handle))
      : unwrap(this.#core.saveEncrypted(this.#handle, password));
  }

  close() {
    return unwrap(this.#core.close(this.#handle));
  }

  [Symbol.dispose]() {
    this.close();
  }
}

// The pdf view addresses the session's one parse by page and annotation
// index, so it holds nothing to close. Fonts, images, content and objects are
// plain values.
export class PdfDocument {
  #core;
  #handle;

  constructor(core, handle) {
    this.#core = core;
    this.#handle = handle;
  }

  pageCount() {
    return unwrap(this.#core.pdfPageCount(this.#handle));
  }

  // Throws past the last page.
  page(index) {
    return new PdfPage(
      this.#core,
      this.#handle,
      unwrap(this.#core.pdfPage(this.#handle, index)),
    );
  }

  pages() {
    return Array.from({ length: this.pageCount() }, (_, index) =>
      this.page(index),
    );
  }

  trailer() {
    return unwrap(this.#core.pdfTrailer(this.#handle));
  }

  catalog() {
    return unwrap(this.#core.pdfCatalog(this.#handle));
  }

  // A null object for a free or absent reference.
  object({ id, generation = 0 }) {
    return unwrap(this.#core.pdfObject(this.#handle, id, generation));
  }
}

// How `core` addresses a `PdfPage` of one of its documents.
let addressOf;

export class PdfPage {
  #core;
  #handle;
  #info;

  static {
    addressOf = (page, core) => {
      if (page.#core !== core) {
        throw new TypeError("a page of another Odr");
      }
      return { handle: page.#handle, index: page.#info.index };
    };
  }

  constructor(core, handle, info) {
    this.#core = core;
    this.#handle = handle;
    this.#info = info;
  }

  index() {
    return this.#info.index;
  }

  reference() {
    return this.#info.reference;
  }

  mediaBox() {
    return this.#info.mediaBox;
  }

  cropBox() {
    return this.#info.cropBox;
  }

  rotation() {
    return this.#info.rotation;
  }

  annotations() {
    return unwrap(
      this.#core.pdfPageAnnotations(this.#handle, this.#info.index),
    ).map(
      (info, index) =>
        new PdfAnnotation(
          this.#core,
          this.#handle,
          this.#info.index,
          index,
          info,
        ),
    );
  }

  fonts() {
    return unwrap(this.#core.pdfPageFonts(this.#handle, this.#info.index));
  }

  images() {
    return unwrap(this.#core.pdfPageImages(this.#handle, this.#info.index));
  }

  // Extracted on each call.
  content() {
    return unwrap(this.#core.pdfPageContent(this.#handle, this.#info.index));
  }

  object() {
    return unwrap(this.#core.pdfPageObject(this.#handle, this.#info.index));
  }

  equals(other) {
    return (
      other instanceof PdfPage &&
      other.#handle === this.#handle &&
      other.#info.index === this.#info.index
    );
  }
}

// A page for `Odr.writePdf`.
export class PdfPageEdit {
  #page;
  #rotation;

  constructor(page, rotation) {
    this.#page = page;
    this.#rotation = rotation;
  }

  static of(page) {
    if (!(page instanceof PdfPage)) {
      throw new TypeError("not a PdfPage");
    }
    return new PdfPageEdit(page, 0);
  }

  static blank() {
    return new PdfPageEdit(null, 0);
  }

  rotated(degrees) {
    return new PdfPageEdit(this.#page, (this.#rotation + degrees) % 360);
  }

  page() {
    return this.#page;
  }

  rotation() {
    return this.#rotation;
  }
}

export class PdfAnnotation {
  #core;
  #handle;
  #page;
  #index;
  #info;

  constructor(core, handle, page, index, info) {
    this.#core = core;
    this.#handle = handle;
    this.#page = page;
    this.#index = index;
    this.#info = info;
  }

  reference() {
    return this.#info.reference;
  }

  subtype() {
    return this.#info.subtype;
  }

  rect() {
    return this.#info.rect;
  }

  contents() {
    return this.#info.contents;
  }

  color() {
    return this.#info.color;
  }

  content() {
    return unwrap(
      this.#core.pdfAnnotationContent(this.#handle, this.#page, this.#index),
    );
  }

  object() {
    return unwrap(
      this.#core.pdfAnnotationObject(this.#handle, this.#page, this.#index),
    );
  }

  equals(other) {
    return (
      other instanceof PdfAnnotation &&
      other.#handle === this.#handle &&
      other.#page === this.#page &&
      other.#index === this.#index
    );
  }
}

export class TextDocument extends Document {
  insertStroke(paragraphId, { points, color, width }) {
    return unwrap(
      coreOf(this).insertStroke(this.handle, paragraphId, points, color, width),
    );
  }
}

export class Spreadsheet extends Document {
  // An empty sheet at `index`; an empty name takes the first free `SheetN`.
  insertSheet(index, name = "") {
    unwrap(coreOf(this).insertSheet(this.handle, index, name));
    return this;
  }

  removeSheet(sheet) {
    unwrap(coreOf(this).removeSheet(this.handle, sheet));
    return this;
  }

  moveSheet(sheet, index) {
    unwrap(coreOf(this).moveSheet(this.handle, sheet, index));
    return this;
  }

  insertStroke(sheet, { points, color, width }) {
    return unwrap(
      coreOf(this).insertStroke(this.handle, sheet, points, color, width),
    );
  }
}

export class Presentation extends Document {
  moveSlide(slideId, index) {
    unwrap(coreOf(this).moveSlide(this.handle, slideId, index));
    return this;
  }

  slideLayouts() {
    return unwrap(coreOf(this).slideLayouts(this.handle));
  }

  insertSlide(index, layout) {
    return unwrap(coreOf(this).insertSlide(this.handle, index, layout));
  }

  insertTextBox(pageId, { x, y, width, height }) {
    return unwrap(
      coreOf(this).insertTextBox(this.handle, pageId, x, y, width, height),
    );
  }

  insertStroke(pageId, { points, color, width }) {
    return unwrap(
      coreOf(this).insertStroke(this.handle, pageId, points, color, width),
    );
  }
}

export class Drawing extends Document {
  insertTextBox(pageId, { x, y, width, height }) {
    return unwrap(
      coreOf(this).insertTextBox(this.handle, pageId, x, y, width, height),
    );
  }

  insertStroke(pageId, { points, color, width }) {
    return unwrap(
      coreOf(this).insertStroke(this.handle, pageId, points, color, width),
    );
  }
}

export class Odr {
  #core;

  constructor(core) {
    this.#core = core;
    this.enums = core.enumTables();
  }

  static async load(moduleOptions) {
    return new Odr(await createOdrModule(moduleOptions));
  }

  version() {
    return this.#core.version();
  }

  identify() {
    return this.#core.identify();
  }

  fileTypes() {
    return this.#core.fileTypes();
  }

  // `name` lets a signature-less format like markdown be detected.
  detect(bytes, name = "") {
    return unwrap(this.#core.detect(bytes, name));
  }

  // `fileType` forces an interpretation instead of detecting one; `name` is as
  // in `detect`.
  open(bytes, { fileType, name = "", ...config } = {}) {
    const handle =
      fileType === undefined
        ? unwrap(this.#core.open(bytes, name, config))
        : unwrap(this.#core.openAs(bytes, name, fileType, config));
    return new Document(this.#core, handle);
  }

  // A new document of `fileType`, one of `enums.FileType`, with one empty
  // paragraph or one empty sheet.
  create(fileType, config = {}) {
    return new Document(
      this.#core,
      unwrap(this.#core.create(fileType, config)),
    );
  }

  // A new pdf's bytes, of the pages in order.
  writePdf(pages) {
    return unwrap(
      this.#core.writePdf(
        pages.map((edit) => ({
          ...(edit.page() && addressOf(edit.page(), this.#core)),
          rotation: edit.rotation(),
        })),
      ),
    );
  }

  setLogger(sink, level = 2) {
    unwrap(this.#core.setLogger(sink, level));
  }

  // The escape hatch for a worker being torn down; prefer closing individually.
  closeAll() {
    unwrap(this.#core.closeAll());
  }
}

export default Odr;
