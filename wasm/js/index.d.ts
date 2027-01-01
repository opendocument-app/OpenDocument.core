/** Hand-written, because the package ships plain JavaScript — see `wasm/AGENTS.md`. */

/** Ordinals, mirroring the C++ enums. Read them from `Odr.enums`, never inline
 * a number: the headers guarantee only that values are appended. */
export interface EnumTables {
  ErrorCode: Record<string, number>;
  FileType: Record<string, number>;
  FileCategory: Record<string, number>;
  TextEncoding: Record<string, number>;
  DocumentType: Record<string, number>;
  HtmlResourceType: Record<string, number>;
  HtmlColorScheme: Record<string, number>;
  HtmlTableGridlines: Record<string, number>;
  HtmlViewportMode: Record<string, number>;
  HtmlViewKind: Record<string, number>;
  HtmlPageLayout: Record<string, number>;
  HtmlEditingScope: Record<string, number>;
  PdfTextMode: Record<string, number>;
  PdfObjectType: Record<string, number>;
  PdfTextRenderingMode: Record<string, number>;
  PdfLineCap: Record<string, number>;
  PdfLineJoin: Record<string, number>;
  PdfPathSegmentType: Record<string, number>;
  EditableContent: Record<string, number>;
  EncryptionState: Record<string, number>;
  LogLevel: Record<string, number>;
}

/** What `Document.setTextStyle` states on a run: the nine properties of
 * `docs/design/document-editing.md`, a toggle as a bool, a colour as
 * `#rrggbb`, a size as a length with a fixed size (`14pt`). */
export interface TextStyle {
  bold?: boolean;
  italic?: boolean;
  underline?: boolean;
  strikethrough?: boolean;
  /** `null` takes a highlight away. */
  highlight?: string | null;
  /** `null` is automatic. */
  color?: string | null;
  size?: string;
  /** A family name, such as `Liberation Sans`. */
  font?: string;
  position?: "normal" | "super" | "sub";
}

/** What `Document.setParagraphStyle` states on a paragraph. */
export interface ParagraphStyle {
  align?: "left" | "center" | "right" | "justify";
  /** The left margin, a CSS length in a fixed unit; `null` takes the
   * paragraph's own away, which the page's `format` does not take. */
  indent?: string | null;
  /** What the first line adds to it, a CSS length in a fixed unit, negative
   * where it hangs, and `null` as above. The page's `format` does not take
   * it. */
  firstLine?: string | null;
}

/** Where `Document.setParagraphList` puts a paragraph: `level` from 0, and
 * `style` an ODF list style's name or a docx `w:numId`. Without a style a
 * neighbour's of the kind serves, else the document's default. */
export interface ParagraphList {
  type: "ordered" | "unordered";
  level: number;
  style?: string;
  /** What the levels of a list made for it are moved in by, a CSS length in a
   * fixed unit, in a text document or an odp; `paragraphList` never states
   * it. */
  indent?: string;
}

/** One level of a list style: `label` is literal text in which `%N`, or
 * `\u0001` and a character of code N, stands for the counter of level N. */
export interface ListLevel {
  format:
    | "none"
    | "bullet"
    | "decimal"
    | "decimal_zero"
    | "letter_lower"
    | "letter_upper"
    | "roman_lower"
    | "roman_upper";
  label: string;
  start: number;
}

/** How a list item was counted: its level's definition, the counter it
 * shares with the items that count together, its level from 0, whether it
 * starts the counter again, and the levels above it. */
export interface ListCount extends ListLevel {
  counter: string;
  level: number;
  restart?: true;
  above?: ListLevel[];
}

/** A list style, an ODF list style's name or a docx `w:numId`, and every
 * level of it from 0. */
export interface ListDefinition {
  style: string;
  /** Where a label change reaches more lists than those of `style`: in
   * docx, every `w:numId` of one `w:abstractNum`. */
  family?: string;
  /** `false` where no item can start the numbering again, as in pptx. */
  restarts?: false;
  /** `true` where the items are all headings, as docx states them. */
  headings?: true;
  /** What every level is moved in by, as `ParagraphList.indent` made it; not
   * known of any other list. */
  indent?: string;
  levels: ListLevel[];
}

/** How a list level marks its items: a number in a format, or a bullet. */
export type ListLabel =
  | {
      format:
        | "decimal"
        | "decimal_zero"
        | "letter_lower"
        | "letter_upper"
        | "roman_lower"
        | "roman_upper";
    }
  | { bullet: string };

/** What `Document.setCellStyle` states on a cell: the keys of `TextStyle`
 * but `highlight`, and the cell's own ground and alignment. */
export interface CellStyle extends Omit<TextStyle, "highlight"> {
  /** `null` takes a fill away. */
  fill?: string | null;
  /** `null` aligns by the value type. */
  align?: "left" | "center" | "right" | null;
}

export interface Capabilities {
  detectByContent: boolean;
  open: boolean;
  decrypt: boolean;
  translateHtml: boolean;
  /** `text()` writes its text. */
  translateText: boolean;
  /** The view this type renders as honors `HtmlConfig.colorScheme`. */
  colorScheme: boolean;
  edit: boolean;
  save: boolean;
  encrypt: boolean;
  /** `annotate()` is supported. */
  annotate: boolean;
  /** `create()` makes a new one. */
  create: boolean;
}

export interface FileTypeInfo {
  fileType: number;
  name: string;
  category: number;
  documentType: number;
  extensions: string[];
  mimeTypes: string[];
  capabilities: Capabilities;
}

export interface Detection {
  /** Most specific last: a zip names the container first, its contents after. */
  fileTypes: number[];
  mimeType: string;
}

/** A cell of a sheet, by the sheet's ordinal. */
export interface SheetPosition {
  sheet: number;
  column: number;
  row: number;
}

/** What `Document.recalculate` did, each list in reading order. */
export interface Recalculation {
  /** The formula cells whose result changed, or that had none before. */
  changed: SheetPosition[];
  /** The cells of a cycle, which have no result. */
  circular: SheetPosition[];
  /** Stale formula cells the evaluator cannot resolve. */
  unevaluated: SheetPosition[];
}

/** What a view leaves out of the sheet it renders. */
export interface SheetCut {
  /** The extent the sheet's cells span. */
  contentRows: number;
  contentColumns: number;
  /** The extent the markup carries. */
  renderedRows: number;
  renderedColumns: number;
}

/** A text placeholder of a slide layout; lengths as `Measure` spells them
 * (`2.1cm`). */
export interface SlidePlaceholder {
  x: string;
  y: string;
  width: string;
  height: string;
}

/** A layout `Document.insertSlide` starts a slide from. */
export interface SlideLayout {
  name: string;
  /** The text placeholders a slide made from it holds, in document order. */
  placeholders: SlidePlaceholder[];
}

/** What `Document.insertSlide` made: the ids an `insertSlide` op names. */
export interface InsertedSlide {
  id: number;
  /** One per placeholder, in document order. */
  frames: number[];
  /** The empty paragraph of each placeholder, for `appendText`. */
  paragraphs: number[];
}

/** What `Document.applyTransaction` did: the session's revision after it,
 * the ids it created, the ops it applied and those that take it back, null
 * where one has none. */
export interface EditResult {
  revision: number;
  ids: Record<string, number>;
  /** The ops as applied, rebased onto the revision: what to broadcast. */
  ops: object[];
  inverse: object[] | null;
}

/** An operation that `Document.editFitting` left out. */
export interface RefusedEdit {
  /** Its place among the operations. */
  index: number;
  /** Its name, such as `setCell`; empty where it states none. */
  op: string;
  /** Why, in English, for a log. */
  message: string;
}

/** What `Document.insertTextBox` made. */
export interface InsertedTextBox {
  id: number;
  /** Its empty paragraph, for `appendText`. */
  paragraph: number;
}

/** Where a text box goes: lengths in a fixed unit (`cm`, `mm`, `in`, `pt`,
 * `pc`, `px`), the size positive. */
export interface TextBoxPlacement {
  x: string;
  y: string;
  width: string;
  height: string;
}

/** A freehand line for `insertStroke`. */
export interface Stroke {
  /** `x0, y0, x1, y1, ...` in points, y down, from the top left of the
   * paragraph's text area, the page or cell A1. One pair is a dot. */
  points: number[];
  /** As `#rrggbb`. */
  color: string;
  /** A length from 1/12700pt to 1584pt, such as `2pt`. */
  width: string;
}

/** Why a rendered page refused an edit: `reason` of `odr.onEditRefused`.
 * `odr.onAnnotationRefused` has `lastPage` too, and `partialDocument` where the
 * view shows only some pages of a pdf, which then cannot be arranged. */
export type EditRefusalReason =
  | "newLine"
  | "formula"
  | "rich"
  | "shapes"
  | "readOnly"
  | "formulaInput"
  | "unsupportedEdit"
  | "range"
  | "unnameableEdit"
  | "outOfScope"
  | "sheetCut"
  | "formulaInvalid"
  | "array"
  | "lastPage"
  | "EditConflict";

/** What `odr.getPosition()` of a rendered page answers and `odr.setPosition`
 * takes: `text` and `y` in a text, `page`, `x` and `y` in a view of pages. */
export interface ReadingPosition {
  text?: number;
  page?: number;
  x?: number;
  y?: number;
}

/** A call of the page's API, posted to a frame rendered with `hostOrigin`: `call` is the name
 * below `odr`, such as `editing.format`. */
export interface HostCall {
  call: string;
  args?: unknown[];
  /** Asks for an `answer` with this id. */
  id?: string | number;
}

/** An `odr.on*` callback, by its name without `on`. */
export type HostCallback =
  | "editModeChange"
  | "editChange"
  | "editRefused"
  | "cellsStale"
  | "selectionChange"
  | "annotationChange"
  | "annotationRefused"
  | "annotationToolChange"
  | "searchChange"
  | "pageChange"
  | "paginationChange"
  | "textScaleChange"
  | "chunksLoaded"
  | "printReady"
  | "positionReached"
  | "ready"
  | "transaction"
  | "presence"
  | "readAloud"
  | "presentationChange"
  | "error"
  | "zoomChange";

/** What a page rendered with `hostOrigin` posts, as a JSON string: a callback, or the `answer` to
 * a call. */
export type HostMessage =
  | {
      type: "answer";
      detail: { id: string | number; value?: unknown; error?: string };
    }
  | { type: HostCallback; detail: unknown };

/** What `odr.onReady` of a rendered page tells, and `odr.getCapabilities()`
 * answers. */
export interface PageCapabilities {
  /** Null where the page was rendered without `editable`. */
  editing: {
    /** False where the document refuses edits. */
    editable: boolean;
    scope: "paragraph" | "document";
    /** The calls of `odr.editing` that the document takes. */
    gestures: string[];
    /** The keys `odr.editing.format` takes. */
    formats: string[];
  } | null;
  annotation: boolean;
  /** Whether `odr.getPage` and `odr.setPage` have pages; a text has them
   * while it is paginated. */
  pages: boolean;
  /** Whether `odr.pagination` is there to turn on and off. */
  pagination: boolean;
  /** Whether a slide show can start. */
  presentation: boolean;
  sheets: boolean;
  search: boolean;
  readAloud: boolean;
  textScale: boolean;
}

export interface View {
  name: string;
  index: number;
  path: string;
  /** `HtmlViewKind`: what the view shows, all of the document or one of its
   * slides, sheets or pages. */
  kind: number;
  /** The first page's size in points; unset for a sheet and where no size is
   * stated. */
  pageSize?: { width: number; height: number };
  /** Set where `spreadsheetLimit` or `spreadsheetCellLimit` cut this view's sheet. */
  sheetCut?: SheetCut;
}

/** A resource the markup links to rather than inlining. Fetch with
 * {@link Document.read}. Empty unless the document carries media, or
 * `embedImages` or `embedFonts` was turned off. */
export interface ExternalResource {
  path: string;
  mimeType: string;
  type: number;
}

export interface Rendered {
  html: string;
  externalResources: ExternalResource[];
}

export interface Content {
  bytes: Uint8Array;
  mimeType: string;
}

/** The permission bits (`/P`) of an encrypted pdf. */
export interface PdfPermissions {
  print: boolean;
  modifyContents: boolean;
  copy: boolean;
  modifyAnnotations: boolean;
  fillForms: boolean;
  copyForAccessibility: boolean;
  assemble: boolean;
  printHighQuality: boolean;
}

/** An indirect object's number and generation. */
export interface PdfObjectReference {
  id: number;
  generation: number;
}

/** In user space, normalized so that `x1 <= x2` and `y1 <= y2`. */
export interface PdfRect {
  x1: number;
  y1: number;
  x2: number;
  y2: number;
}

/** Maps `(x, y)` to `(a x + c y + e, b x + d y + f)`. */
export interface PdfMatrix {
  a: number;
  b: number;
  c: number;
  d: number;
  e: number;
  f: number;
}

export interface PdfPoint {
  x: number;
  y: number;
}

export interface PdfColor {
  red: number;
  green: number;
  blue: number;
  alpha: number;
}

export interface PdfPathSegment {
  /** One of `enums.PdfPathSegmentType`. */
  type: number;
  /** A cubic's first control point. */
  control1: PdfPoint;
  /** A cubic's second control point. */
  control2: PdfPoint;
  end: PdfPoint;
}

export interface PdfSubpath {
  start: PdfPoint;
  segments: PdfPathSegment[];
  closed: boolean;
}

/**
 * An object as the parsed file holds it. A reference stays a reference; read
 * what it points to with `PdfDocument.object`.
 * Integer values outside JavaScript's safe integer range lose precision.
 */
export type PdfObject =
  | { type: number; value: null }
  | { type: number; value: boolean }
  | { type: number; value: number }
  /** a string, decrypted */
  | { type: number; value: Uint8Array }
  /** a name */
  | { type: number; value: string }
  | { type: number; value: PdfObject[] }
  /** a dictionary, a stream's too; the record has no prototype */
  | { type: number; value: Record<string, PdfObject> }
  | { type: number; value: PdfObjectReference };

/** A font a page names in its resources. */
export interface PdfFont {
  /** `null` for a font written directly into its resource dictionary. */
  reference: PdfObjectReference | null;
  /** `/Subtype`: `Type1`, `TrueType`, `Type0`, `Type3`, … */
  subtype: string;
  /** `/BaseFont`, with a subset's tag. */
  name: string | null;
  isEmbedded: boolean;
}

/** An image XObject. */
export interface PdfImage {
  reference: PdfObjectReference;
  /** In samples; 0 where the file states none. */
  width: number;
  height: number;
  /** A jpeg, converted to rgb where needed, or a png. Empty for a stencil
   * mask and where the image cannot be decoded. */
  data: Uint8Array;
  /** `image/jpeg` or `image/png`; empty with `data`. */
  mimeType: string;
}

/** A run of text one show-text operator paints. */
export interface PdfText {
  kind: "text";
  /** Text space to user space, without the font size. */
  transform: PdfMatrix;
  /** `null` where the font the run names is not in the resources. */
  font: PdfFont | null;
  size: number;
  /** Empty where the file maps the codes to no Unicode. */
  text: string;
  /** The advance in text space. */
  width: number;
  /** One of `enums.PdfTextRenderingMode`. */
  renderingMode: number;
  fillColor: PdfColor;
  strokeColor: PdfColor;
  fillAlpha: number;
  strokeAlpha: number;
}

/** A path one painting operator paints. */
export interface PdfPath {
  kind: "path";
  subpaths: PdfSubpath[];
  fill: boolean;
  stroke: boolean;
  /** The even-odd rule fills, else the nonzero winding number rule. */
  evenOdd: boolean;
  /** Whether a pattern fills, which `fillColor` does not describe. */
  hasFillPattern: boolean;
  fillColor: PdfColor;
  strokeColor: PdfColor;
  fillAlpha: number;
  strokeAlpha: number;
  /** In user space; 0 is the thinnest line a device draws. */
  lineWidth: number;
  /** One of `enums.PdfLineCap`. */
  lineCap: number;
  /** One of `enums.PdfLineJoin`. */
  lineJoin: number;
  miterLimit: number;
  /** In user space; empty for a solid line. */
  dashArray: number[];
  dashPhase: number;
}

/** An image painted by `Do` or written inline. */
export interface PdfImageDraw {
  kind: "image";
  /** The image's unit square to user space. */
  transform: PdfMatrix;
  alpha: number;
  /** As `PdfImage.data`, with a stencil mask painted in its colour. */
  data: Uint8Array;
  mimeType: string;
  /** `null` for an inline image and a stencil mask. */
  image: PdfImage | null;
}

/** A shading painted over the clip by `sh`. */
export interface PdfShadingFill {
  kind: "shading";
  /** Shading space to user space. */
  transform: PdfMatrix;
  alpha: number;
}

/** A transparency group, painted as a unit. */
export interface PdfGroup {
  kind: "group";
  content: PdfContent[];
  alpha: number;
}

/** One thing a page paints, in paint order. */
export type PdfContent =
  PdfText | PdfPath | PdfImageDraw | PdfShadingFill | PdfGroup;

/**
 * A parsed pdf, read-only. It addresses its document's session, so closing
 * the document ends it.
 */
export declare class PdfDocument {
  pageCount(): number;
  /** @throws OdrError past the last page */
  page(index: number): PdfPage;
  pages(): PdfPage[];
  trailer(): PdfObject;
  catalog(): PdfObject;
  /** A null object for a free or absent reference. */
  object(reference: { id: number; generation?: number }): PdfObject;
}

export declare class PdfPage {
  /** Its place in the document, from 0. */
  index(): number;
  reference(): PdfObjectReference;
  /** Inherited where the page states none; US Letter where no ancestor does. */
  mediaBox(): PdfRect;
  /** What a viewer shows; the media box where the page states none. */
  cropBox(): PdfRect;
  /** Clockwise, as displayed: 0, 90, 180 or 270. */
  rotation(): number;
  annotations(): PdfAnnotation[];
  /** The fonts its resources name, by resource name. */
  fonts(): PdfFont[];
  /** The images its resources name, by resource name. */
  images(): PdfImage[];
  /** What its content stream paints, in paint order. Extracted on each call. */
  content(): PdfContent[];
  object(): PdfObject;
  equals(other: unknown): boolean;
}

/** A page for `Odr.writePdf` to write. */
export declare class PdfPageEdit {
  private constructor();
  static of(page: PdfPage): PdfPageEdit;
  /** In the size and rotation of the page before it, or of the first that is
   * not blank. */
  static blank(): PdfPageEdit;
  /** Turned clockwise by `degrees` more, a multiple of 90. */
  rotated(degrees: number): PdfPageEdit;
  /** `null` for a blank page. */
  page(): PdfPage | null;
  /** What is added to the rotation of the page, less than a full turn. */
  rotation(): number;
}

export declare class PdfAnnotation {
  /** `null` for an annotation written directly into the page's `/Annots`. */
  reference(): PdfObjectReference | null;
  /** `/Subtype`; empty where the file states none. */
  subtype(): string;
  rect(): PdfRect | null;
  /** `/Contents`. */
  contents(): string | null;
  /** `null` where `/C` is absent or empty, which means transparent. */
  color(): PdfColor | null;
  /** What its normal appearance paints, in the page's user space. */
  content(): PdfContent[];
  object(): PdfObject;
  equals(other: unknown): boolean;
}

/** One face of a family; `weight` and `style` as `@font-face` takes them. */
export type HtmlFontFace = {
  family: string;
  weight?: "normal" | "bold";
  style?: "normal" | "italic";
} & ({ url: string } | { path: string });

/** Where the fonts a document names come from. */
export type HtmlFontSource =
  | { type: "document" }
  | { type: "system" }
  | { type: "directory"; path: string }
  | { type: "faces"; faces: HtmlFontFace[] };

/** Anything omitted keeps the library's default. */
export interface HtmlConfig {
  embedImages?: boolean;
  /** Embed every font file `fontSources` offers, used or not; a `url` stays a
   * link. Unlike in the other packages on by default; off, they are linked,
   * and `read` gives them. */
  embedFonts?: boolean;
  /** Load the images a document names outside itself, and keep its relative links. */
  allowExternalContent?: boolean;
  editable?: boolean;
  /** How far an edit in a document view may reach; the page refuses the rest. */
  editingScope?: number;
  /** What an empty frame on a slide or drawing page shows while editing; unset shows "Add text". */
  editingFramePrompt?: string;
  /** Carry the module that takes another participant's edits past the page's own. */
  collaborativeEditing?: boolean;
  keyboardNavigation?: boolean;
  keyboardShortcuts?: boolean;
  /** Whether a click opens the sheet editor; unset asks the pointer. */
  sheetEditOnClick?: boolean;
  /** The function, as a path from `window`, that takes every `odr.on*` callback as a JSON string. */
  hostMessageHandler?: string;
  /** The origin of the page that embeds the html in a frame, such as `location.origin`. That page
   * then posts a `HostCall` to the frame and gets `HostMessage`s back; see the README. */
  hostOrigin?: string;
  textDocumentMargin?: boolean;
  /** Progressive block pagination; runtime controls are odr.pagination. */
  textDocumentPagination?: boolean;
  textDocumentPageBreaks?: boolean;
  textDocumentPageBorders?: boolean;
  textDocumentPageAnimation?: boolean;
  /** The size the text of a text document opens at, 1 being the size it states; the page's odr.setTextScale changes it. */
  textScale?: number;
  /** Ends the class names, the ids and the pdf fonts the renderer makes up, so that views of several files fit into one page. A `-`, then letters, digits, `-` and `_`. */
  nameSuffix?: string;
  /** Write a view as an element to put into another page: its styles and its content, without `<html>`, `<head>` and scripts. */
  fragment?: boolean;
  formatHtml?: boolean;
  /** Lay out only the lines, rows, pages and slides near the viewport; on by default. */
  lazyLayout?: boolean;
  pageRangeBegin?: number;
  pageRangeEnd?: number;
  colorScheme?: number;
  /** Largest sheet region written, per axis; `null` drops the cap. */
  spreadsheetLimit?: { rows: number; columns: number } | null;
  /** Most cells written for one sheet; `null` drops the budget. */
  spreadsheetCellLimit?: number | null;
  spreadsheetGridlines?: number;
  /** Whether the page draws the empty grid past a sheet's content; on by
   * default. */
  spreadsheetGrid?: boolean;
  /** Bytes buffered while collecting sheet styles. */
  spreadsheetStyleBuffer?: number;
  viewportMode?: number;
  /** `HtmlPageLayout`: sheets, slides and pages in one column, or one shown
   * at a time and turned by the page's `odr.setPage`. */
  pageLayout?: number;
  /** Each slide, drawing page and pdf page as a sheet on a backdrop; false runs
   * them edge to edge. */
  pageBorders?: boolean;
  /** The width the output is shown at, in css pixels; fits paged content to it. */
  viewportWidth?: number;
  /** The zoom the view opens at, 1 being actual size; unset follows the fit. */
  initialZoom?: number;
  /**
   * The least distance the generated content keeps from the view's border, per
   * side, as a css length (e.g. `"3mm"`). A given side raises the inset the
   * view already has, never lowers it.
   */
  minContentMargin?: {
    top?: string;
    right?: string;
    bottom?: string;
    left?: string;
  };
  pdfTextMode?: number;
  /** Whether an armed annotation tool marks each selection as it is made. */
  pdfAnnotationMarkOnSelection?: boolean;
  /** Honor `permissions()`, as pdf.js `enablePermissions` does. */
  pdfEnforcePermissions?: boolean;
  /** Asked in order; the default is the document's fonts, then the system's. */
  fontSources?: HtmlFontSource[];
}

export interface OpenOptions extends HtmlConfig {
  /** Force an interpretation instead of detecting one. */
  fileType?: number;
  /** The upload's name; lets a signature-less format like markdown be
   * detected. */
  name?: string;
}

/** `name` is the C++ exception type: `WrongPassword`, `UnsupportedFileType`, … */
export declare class OdrError extends Error {
  /** `odr::ErrorCode`, the number every binding reports — the same space the
   * rendered page uses for `odr.onError` and `odr.onEditRefused`. Prefer it
   * over `name` for anything but a log. */
  code: number;
  /** Set when `name` is `UnsupportedFileType`. */
  fileType?: number;
}

export declare class Document {
  /** Pass this across `postMessage`, never the `Document` — the wrapper's state
   * is in private fields and clones away to an empty object. */
  readonly handle: number;

  /** Shares this session, so closing either closes both.
   * @throws OdrError `WrongDocumentType` for another document type */
  asTextDocument(): TextDocument;
  /** Shares this session, so closing either closes both.
   * @throws OdrError `WrongDocumentType` for another document type */
  asSpreadsheet(): Spreadsheet;
  /** Shares this session, so closing either closes both.
   * @throws OdrError `WrongDocumentType` for another document type */
  asPresentation(): Presentation;
  /** Shares this session, so closing either closes both.
   * @throws OdrError `WrongDocumentType` for another document type */
  asDrawing(): Drawing;

  readonly fileType: number;
  /** The name passed to `open`; empty where none was. */
  readonly fileName: string;

  meta(): Record<string, unknown>;
  capabilities(): Capabilities;
  isPasswordEncrypted(): boolean;
  /** @throws OdrError `WrongPassword` */
  decrypt(password: string): this;

  /** Takes `config` in place of the one given to `open`, for `listViews`,
   * `render` and `read` from now on. The file is not decoded again, and edits
   * stay. What `config` does not name has its default, not its earlier value. */
  configure(config?: HtmlConfig): this;
  listViews(): View[];
  /** With the default `embedImages` and `embedFonts`, `html` is self-contained and can go
   * straight into a `blob:` iframe. */
  render(index?: number): Rendered;
  /** The text in reading order, for speech or search; edits included.
   * @throws OdrError `UnsupportedFileType` where `capabilities().translateText`
   * is false. */
  text(): string;
  read(path: string): Content;

  /** What a user can change in this file so that it can be written back, as an
   * `EditableContent`: `document` or `text` with `edit`, `marks` with
   * `annotate`. It answers `isEditable`, `isSavable` and `isAnnotatable` in
   * one. */
  editableContent(): number;
  /** `capabilities()` narrowed to this document. */
  isEditable(): boolean;
  isSavable(encrypted?: boolean): boolean;
  /** Lets a document that was decrypted be saved without a password, which
   * writes its content in the clear. */
  removePassword(): this;
  /** The language the document states for its content, as a BCP 47 tag such
   * as `de-DE`; null where it states none. */
  locale(): string | null;
  /** Applies what the rendered page's `odr.generateDiff()` collected. A plain
   * text file takes its `setContent` envelope, and the next render shows it.
   * @throws OdrError `NoDocumentFile` for a file that is neither */
  edit(diff: string): this;
  /** Applies what it can of a diff that `edit` refuses, and answers the
   * operations it left out. It skips a refused operation that only sets a
   * property or a cell, and leaves out all that follow any other. A plain text
   * file takes its one operation or throws, as in `edit`.
   * @throws OdrError for what is no version-3 envelope */
  editFitting(diff: string): RefusedEdit[];
  /** Applies one transaction a connected page submitted
   * (`odr.editing.connect`), rolling back reversible edits on failure.
   * A failed rollback invalidates the session; reload the document.
   * @throws OdrError for one it refuses, which leaves the revision as it was */
  applyTransaction(transaction: string | object): EditResult;
  /** The transactions `applyTransaction` applied so far. */
  editRevision(): number;

  /**
   * Structural edits, by the id the render wrote into the page as
   * `data-odr-id`. Each returns the id of what it created; nothing crosses as
   * a handle. `edit` above is the same operations as one batch.
   *
   * A slide goes with what the format keeps for it, and its view from the
   * next `listViews`.
   * @throws OdrError `UnsupportedOperation` where the engine cannot write,
   *   `OdrError` for an id this document does not hold.
   */
  removeElement(id: number): this;
  insertTextBefore(anchorId: number, text: string): number;
  insertTextAfter(anchorId: number, text: string): number;
  appendText(parentId: number, text: string): number;
  /**
   * States `style` on one run and leaves what it does not name. A property
   * set is written, never removed; `highlight: null` takes a highlight away.
   * The same object the page's `odr.editing.format` takes.
   * @throws OdrError for a property it does not know
   */
  setTextStyle(id: number, style: TextStyle): this;
  /**
   * States `style` on the cell at (`column`, `row`) of the `sheet`-th sheet
   * and leaves what it does not name.
   * @throws OdrError for a property it does not know
   */
  setCellStyle(
    sheet: number,
    column: number,
    row: number,
    style: CellStyle,
  ): this;
  /** `setCellStyle` on every cell of the row, also past what the file states. */
  setRowStyle(sheet: number, row: number, style: CellStyle): this;
  /** `setCellStyle` on every cell of the column, also past what the file states. */
  setColumnStyle(sheet: number, column: number, style: CellStyle): this;
  /**
   * Inserts `count` empty rows at `row`, shifting cells and references.
   * @throws OdrError `UnsupportedOperation` if the edit
   * pushes a cell off-grid.
   */
  insertRows(sheet: number, row: number, count: number): this;
  /**
   * Deletes `count` rows at `row`; deleted references become `#REF!`.
   * @throws OdrError `UnsupportedOperation` if the edit takes only
   * the start of a merge.
   */
  deleteRows(sheet: number, row: number, count: number): this;
  /**
   * Inserts `count` empty columns at `column`, shifting cells and references.
   * @throws OdrError `UnsupportedOperation` if the edit
   * pushes a cell off-grid.
   */
  insertColumns(sheet: number, column: number, count: number): this;
  /**
   * Deletes `count` columns at `column`; deleted references become `#REF!`.
   * @throws OdrError `UnsupportedOperation` if the edit takes only
   * the start of a merge.
   */
  deleteColumns(sheet: number, column: number, count: number): this;
  /**
   * Recalculates stale formulas and stores their results; save does this after
   * edits. Empty for a document that is no spreadsheet.
   * @throws OdrError `UnsupportedOperation` if repeated formulas exceed the
   * recalculation limit.
   */
  recalculate(): Recalculation;
  /**
   * States `style` on one paragraph and leaves what it does not name. The
   * same object the page's `odr.editing.format` takes.
   * @throws OdrError for a property or a value it does
   * not know
   */
  setParagraphStyle(id: number, style: ParagraphStyle): this;
  /** The list a paragraph is an item of, `null` where it is in none. */
  paragraphList(id: number): ParagraphList | null;
  /**
   * Puts a paragraph into `list` - of the list before it where that has the
   * style, else of the one after, else of a new one - or out of its list
   * where `list` is `null`; the items after it count on. Indents the
   * paragraph states itself stay and win over the level's in a text
   * document.
   * @throws OdrError `UnsupportedOperation` for a level more than one
   * deeper than the item before
   */
  setParagraphList(id: number, list: ParagraphList | null): this;
  /** How the item a paragraph opens was counted, `null` where it is in no
   * list or the engine states none. */
  listItemCount(id: number): ListCount | null;
  /** The style and levels of the list a paragraph is an item of, `null`
   * where it is in none or the engine states none. */
  listDefinition(id: number): ListDefinition | null;
  /**
   * The number a paragraph's list item starts the numbering at - the first
   * item of a list that continues no other, and one given a start - or
   * `null` where it counts on.
   * @throws OdrError `ValueNotStated` where it is in no list
   */
  listStart(id: number): number | null;
  /**
   * Starts the numbering again at `start`, from 1, at a paragraph's list
   * item, or lets it count on where `start` is `null`; on the first item of
   * a list, `null` continues the nearest numbered list before it.
   * @throws OdrError `UnsupportedOperation` for a nested item, a bulleted
   * level or a paragraph in no list
   */
  setListStart(id: number, start: number | null): this;
  /**
   * How a paragraph's level of its list marks its items.
   * @throws OdrError `ValueNotStated` where it is in no list
   */
  listLabel(id: number): ListLabel | { format: "none" };
  /**
   * Marks the items at a paragraph's level, in every list of its list's
   * style, with `label`: another number format for a numbered level,
   * another glyph for a bulleted one.
   * @throws OdrError `UnsupportedOperation` for a switch between the two,
   * which is `setParagraphList`'s, and for a paragraph in no list
   */
  setListLabel(id: number, label: ListLabel): this;
  /** `afterId` of 0 splits before every child. */
  splitParagraph(paragraphId: number, afterId?: number): number;
  mergeParagraphWithNext(paragraphId: number): this;
  insertParagraphAfter(paragraphId: number): number;

  /**
   * Whether this pdf can take annotations — false for one declaring an
   * `/Encrypt`, or whose cross-reference table had to be rebuilt.
   */
  isAnnotatable(): boolean;

  /** What `/P` states, or `null` without an `/Encrypt`. */
  permissions(): PdfPermissions | null;

  /**
   * Applies markup annotations to a pdf and returns the annotated bytes.
   *
   * @param annotations what the rendered page's
   *   `odr.annotation.getAnnotations()` collected.
   * @param sources other open pdfs, to take pages of from version 3 on:
   *   `{"source": "invoice", "page": 4}` in `pages` is page 4 of
   *   `sources.invoice`.
   */
  annotate(annotations: string, sources?: Record<string, Document>): Uint8Array;

  /**
   * A new pdf, without encryption, of the picked pages with their marks. Also
   * works where `isAnnotatable()` is false.
   *
   * @param edits the JSON `annotate` takes. Its `pages` lists the pages in
   *   order, each `{"page": index}` or `{"blank": true}`, optionally with
   *   `rotate` degrees; without it, all are written.
   * @param sources as `annotate` takes them.
   */
  exportPages(edits: string, sources?: Record<string, Document>): Uint8Array;

  /**
   * A read-only view of a pdf's pages and objects, sharing this session.
   * @throws OdrError `NoPdfFile` for another file
   */
  pdfDocument(): PdfDocument;
  /** The document's bytes, not the rendered html. A plain text file saves as
   * UTF-8, whatever its source encoding.
   * @throws OdrError `UnsupportedOperation` where the format cannot be saved,
   *   and for a password that is empty or holds a NUL */
  save(password?: string): Uint8Array;

  /** Idempotent; returns whether it released anything. */
  close(): boolean;
  [Symbol.dispose](): void;
}

export declare class TextDocument extends Document {
  /** A freehand line that hangs on a paragraph and moves with it. Answers its
   * id. */
  insertStroke(paragraphId: number, stroke: Stroke): number;
}

export declare class Spreadsheet extends Document {
  /**
   * An empty sheet at `index` among the sheets; an empty `name` takes the
   * first free `SheetN`. The views list it from the next `listViews`.
   * @throws OdrError for a name another sheet has,
   * ignoring case, or one Excel and LibreOffice refuse.
   */
  insertSheet(index: number, name?: string): this;
  /**
   * Removes the `sheet`-th sheet; a reference to it becomes `#REF!`.
   * @throws OdrError for the last sheet of a workbook.
   */
  removeSheet(sheet: number): this;
  /** Puts the `sheet`-th sheet at `index` among the sheets, counted after the
   * move. */
  moveSheet(sheet: number, index: number): this;
  /** A freehand line on the `sheet`-th sheet, which stays where it is as rows
   * and columns come and go. Answers its id. */
  insertStroke(sheet: number, stroke: Stroke): number;
}

export declare class Presentation extends Document {
  /** The layouts `insertSlide` starts a slide from; empty where the engine
   * cannot insert a slide. */
  slideLayouts(): SlideLayout[];
  /**
   * An empty slide at `index` among the slides, holding the text
   * placeholders of the `layout`-th of `slideLayouts`. The views list it
   * from the next `listViews`.
   */
  insertSlide(index: number, layout: number): InsertedSlide;
  /** Puts the slide `slideId` at `index` among the slides, counted after the
   * move. Remove one with `removeElement`. */
  moveSlide(slideId: number, index: number): this;
  /** An empty text box on a slide, drawing no fill and no outline. */
  insertTextBox(pageId: number, placement: TextBoxPlacement): InsertedTextBox;
  /** A freehand line on a page, above what is there. Answers its id. */
  insertStroke(pageId: number, stroke: Stroke): number;
}

export declare class Drawing extends Document {
  /** An empty text box on a drawing page, drawing no fill and no outline. */
  insertTextBox(pageId: number, placement: TextBoxPlacement): InsertedTextBox;
  /** A freehand line on a page, above what is there. Answers its id. */
  insertStroke(pageId: number, stroke: Stroke): number;
}

export declare class Odr {
  readonly enums: EnumTables;

  static load(moduleOptions?: Record<string, unknown>): Promise<Odr>;

  version(): string;
  /** Version, commit and dirty flag. Reads "unknown version" on an unreleased
   * build, which is correct — `main` carries none. */
  identify(): string;
  /** Every known type, enough to populate an `<input accept>` or a PWA
   * manifest's file handlers without opening anything. */
  fileTypes(): FileTypeInfo[];
  detect(bytes: Uint8Array, name?: string): Detection;
  open(bytes: Uint8Array, options?: OpenOptions): Document;
  /** A new document of `fileType`, with one empty paragraph or one empty
   * sheet. Throws `UnsupportedFileType` for a type that cannot be created. */
  create(fileType: number, config?: HtmlConfig): Document;
  /** A new pdf, without encryption, of `pages` in order. They may be of several
   * documents, all still open and of this `Odr`. The document information is
   * that of the first page's document. */
  writePdf(pages: PdfPageEdit[]): Uint8Array;
  /** Applies to documents opened after the call. Null silences it again. */
  setLogger(
    sink: ((level: number, message: string) => void) | null,
    level?: number,
  ): void;
  /** Releases every open document; prefer closing them individually. */
  closeAll(): void;
}

export default Odr;
