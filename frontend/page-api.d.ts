/** The API a rendered page puts on `window.odr`, for the app or the page that
 * shows it. A media or a font view has no scripts, so no `window.odr`. */

declare global {
  interface Window {
    odr: OdrPage;
  }
}

/** What `window.odr` is: the document on `<body>`, which the page creates by
 * itself, and the way to create one elsewhere. */
export interface OdrPage extends Odr {
  /** Set to `false` ahead of the scripts, as `window.odr = {autoStart: false}`,
   * it leaves the documents to the host. `window.odr` then is none, and only
   * has `create`. */
  autoStart?: boolean;
  /** Makes a document of the markup of a view, in `root`: of a render with
   * `HtmlConfig::fragment` the element of class `odr-document`. It offers what
   * `window.odr` offers for a page, with callbacks of its own, and
   * {@link Odr.onReady} is called after this returned. A page holds any number
   * of them, each rendered with a `name_suffix` of its own, and with
   * `lazy_loading` a `resource_locator` that keeps the files of each apart. It
   * scrolls with the window, or the nearest element around `root` that does, so
   * `root` itself must not. Throws for a `root` that is in a document or around
   * one, and for a name in `callbacks` that is none. */
  create(root: HTMLElement, callbacks?: OdrCallbacks | null): Odr;
}

/** The callbacks of a document, which can also be set on it later. */
export type OdrCallbacks = Pick<Odr, Extract<keyof Odr, `on${string}`>>;

/** What a page offers its host. A member that only some views have is optional;
 * {@link Odr.getCapabilities} tells what this one has. */
export interface Odr {
  /** Ends the document: its listeners, timers and overlays go, no callback is
   * called again, and every other member of it is gone. The markup stays as
   * last edited, for the host to remove, and can be created anew. What was not
   * saved is lost, so read `editing.getOperations()` first. A second call does
   * nothing. It may be called from inside a callback, also as
   * `this.destroy()` in one that comes before `create` returned. */
  destroy(): void;

  /** Tells what this page offers, so a host can hide the controls it has no use
   * for. {@link Odr.onReady} hands over the same. */
  getCapabilities(): PageCapabilities;
  /** Tells what the user is in the middle of. A host asks before it renders
   * anew, or before a swipe turns the page. */
  getActivity(): PageActivity;

  /** The zoom applied. 1 is actual size, without the browser's own zoom. */
  getZoom(): number;
  /** Whether the zoom follows the width of the window, as it does until
   * `setZoom`. */
  isZoomFitted(): boolean;
  /** Zooms to `value`, held between 0.1 and 10, and answers the zoom applied.
   * What is not a finite number changes nothing. */
  setZoom(value: number, focus?: ZoomFocus | null): number;
  /** Multiplies the zoom by `factor`, and answers the zoom applied. */
  adjustZoom(factor: number, focus?: ZoomFocus | null): number;
  /** Goes back to the zoom that fits the window, and answers it. */
  resetZoom(focus?: ZoomFocus | null): number;
  /** Whether Ctrl with the wheel and the pinch of a trackpad zoom the document
   * around the pointer, instead of the web view. Off until a host asks for it.
   * Fingers on a screen stay the web view's. */
  setPointerZoom(enabled: boolean): void;
  /** The box of an element in CSS pixels of the window, at any zoom: the
   * coordinates `document.elementFromPoint` takes. Null without an element. */
  getViewportRect(element: Element | Range | null): ViewportRect | null;
  /** Shows a page rendered for the system's colors as light or dark. Null
   * follows the system again. A page rendered for one scheme stays as it is. */
  setColorScheme(scheme: "light" | "dark" | null): void;

  /** The size of the text, 1 being what the document states. Only in a text
   * document. */
  getTextScale?(): number;
  /** Scales the text and wraps its lines anew. `value` is held between 0.5 and
   * 4. Answers the scale applied. Only in a text document. */
  setTextScale?(value: number): number;

  /** The number of pages, slides or sheets, 0 in a view without. It grows while
   * a text is being paginated. */
  getPageCount(): number;
  /** The pages, slides or sheets in order, for a host that lists them. */
  getPages(): PageInfo[];
  /** The box of a page in CSS pixels of the window, at any zoom, for a host that
   * takes a picture of it. It moves as the reader scrolls. Null for an index
   * that names no page, and for a page that does not show. */
  getPageRect(index: number): ViewportRect | null;
  /** The index of the current page, from 0: the one shown, or where all show,
   * the one at the top of the screen, also under a pinch zoom. Once less than
   * half of that one is left, it is the next. Null without pages. */
  getPage(): number | null;
  /** Goes to a page, counted from 0. False for an index that names none. A page
   * that pagination has not reached answers true and is shown once it is
   * there. A cell open for editing is finished where its sheet goes. */
  setPage(index: number): boolean;
  /** Where the reader is, to keep and hand to `setPosition` in another render
   * of the same file. */
  getPosition(): ReadingPosition;
  /** Goes to a position. Resolves to whether it got there, false at once for a
   * position this view does not have. The reader's own scrolling ends it. */
  setPosition(
    position: ReadingPosition,
    options?: TimeoutOptions | null,
  ): Promise<boolean>;

  /** Whether `onLinkPress` is called for links out of the document and the
   * entries of an archive, instead of the browser following them. Off until a
   * host asks for it, as one whose web view tells it of navigations needs none.
   * Links within the document stay the page's. While editing, only a click with
   * Ctrl or Cmd is told. */
  setLinksToHost(enabled: boolean): void;
  /** Puts the focus on an entry of an archive, by the `href` that
   * `onLinkPress` gave. False where there is none. */
  focusEntry(href: string): boolean;

  /** Loads all that a print needs. Await it before printing. It never rejects.
   * With `page`, the print shows only that page, slide or sheet, until it is
   * over or this is called again. */
  preparePrint(options?: PrintOptions | null): Promise<PrintReadyDetail>;
  readonly chunks: OdrChunks;

  /** Highlights every occurrence of a text, selects the first and answers how
   * many are known by now. The rest comes with {@link Odr.onSearchChange}. An
   * empty text ends the search. Not in an image view. */
  search?(text: string | null): number;
  /** Selects the next hit, after the last one the first, and answers the count.
   * Another `text` than the one searched for starts a new search. Not in an
   * image view. */
  searchNext?(text?: string | null): number;
  /** Selects the hit before, as `searchNext` does the next. Not in an image
   * view. */
  searchPrevious?(text?: string | null): number;
  /** Resolves to the full count of the search under way, or to null where
   * another search or `resetSearch` replaced it. Not in an image view. */
  searchDone?(): Promise<number | null>;
  /** Ends the search and takes its highlights away. Not in an image view. */
  resetSearch?(): void;

  /** Selects a cell of the current sheet and scrolls to it, both indices from
   * 0. False for a cell past the sheet. Only in a spreadsheet. */
  goToCell?(column: number, row: number): boolean;
  /** The sheet the reader is in. Only in a spreadsheet. */
  readonly sheet?: OdrSheet;
  /** The sheets of the page, in order. Only in a spreadsheet. */
  readonly sheets?: readonly OdrSheet[];

  /** The same as {@link OdrEditing.getOperations}. In a document and a text
   * file. */
  generateDiff?(): string;
  /** In a document and a text file, also where they cannot be edited. */
  readonly editing?: OdrEditing;
  /** Only in a pdf. */
  readonly annotation?: OdrAnnotation;
  /** Only in a text document. */
  readonly pagination?: OdrPagination;
  /** Only in a presentation. */
  readonly presentation?: OdrPresentation;
  /** In a document, a text file and a pdf. */
  readonly readAloud?: OdrReadAloud;
  /** In a document, where the browser can load fonts from a script. */
  readonly fonts?: OdrFonts;

  /** Called once the scripts of the page have run. */
  onReady?: (detail: PageCapabilities) => void;
  /** Called when the zoom was applied, with whether it follows the window. */
  onZoomChange?: (zoom: number, followsFit: boolean) => void;
  /** Called with the new scale of the text. */
  onTextScaleChange?: (scale: number) => void;
  /** Called when the current page or the number of pages changed. */
  onPageChange?: (detail: PageChangeDetail) => void;
  /** Called when a `setPosition` ended. */
  onPositionReached?: (detail: PositionReachedDetail) => void;
  /** Called when a `preparePrint` ended. */
  onPrintReady?: (detail: PrintReadyDetail) => void;
  /** Called when a link out of the document or an entry of an archive was
   * pressed, after `setLinksToHost(true)`. */
  onLinkPress?: (detail: LinkPressDetail) => void;
  /** Called when a `chunks.loadAll` ended. */
  onChunksLoaded?: (detail: ChunksLoadedDetail) => void;
  /** Called when the hits or the selected one changed. */
  onSearchChange?: (detail: SearchChangeDetail) => void;
  /** Called as pages are laid out, when that is done for now, and when
   * pagination starts or stops. */
  onPaginationChange?: (detail: PaginationState) => void;
  /** Called at each slide and step of a show, and when it stops. */
  onPresentationChange?: (detail: PresentationChangeDetail) => void;
  /** Called with the next text to speak. Null says that nothing follows until
   * `next` or `start`. `stop` does not call it. */
  onReadAloud?: (detail: Utterance | null) => void;
  /** Called when editing was turned on or off, or `enable` was refused. */
  onEditModeChange?: (detail: EditModeChangeDetail) => void;
  /** Called when the edits to save changed. */
  onEditChange?: (detail: EditChangeDetail) => void;
  /** Called when the page did not take an edit. The same refusal is told once
   * within two seconds. */
  onEditRefused?: (detail: EditRefusedDetail) => void;
  /** Called while editing when the selection shows another style, or goes into
   * a table or out of it: a key for each property on which all that is selected
   * agrees. */
  onSelectionChange?: (detail: SelectionStyle) => void;
  /** Called when `editing.setTool` armed another tool or none, and when
   * leaving the edit mode puts the tool down. */
  onDrawingToolChange?: (detail: DrawingToolChangeDetail) => void;
  /** Called when other formula cells show an outdated result, once for each
   * sheet that has another set of them, also one that does not show. */
  onCellsStale?: (detail: CellsStaleDetail) => void;
  /** Called with an edit to send to the session, where `connect` got no
   * `submit`. */
  onTransaction?: (detail: TransactionMessage) => void;
  /** Called with this page's selection to send to the other participants, where
   * `connect` got no `submit`. */
  onPresence?: (detail: PresenceMessage) => void;
  /** Called when the pending annotations or page changes changed, for what the
   * reader draws once they end it. */
  onAnnotationChange?: (detail: AnnotationChangeDetail) => void;
  /** Called when a page of a pdf could not be changed. */
  onAnnotationRefused?: (detail: AnnotationRefusedDetail) => void;
  /** Called when another annotation tool was armed, or none. */
  onAnnotationToolChange?: (detail: AnnotationToolChangeDetail) => void;
  /** Called when the page can no longer record or stream the edits. `code` is
   * an `ErrorCode`, and `message` is English, for a log. */
  onError?: (code: number, message: string) => void;
}

/** What {@link Odr.getActivity} answers. */
export interface PageActivity {
  /** A word is being composed, as on a phone's keyboard, and not yet
   * written. */
  composing: boolean;
  /** A button, a finger or the pen is held down. */
  pressed: boolean;
  /** Whether a swipe is free to turn the page: no text is selected or being
   * composed, no drawing or annotation tool is armed, and no show runs. */
  swipeable: boolean;
}

/** What {@link Odr.getCapabilities} answers. */
export interface PageCapabilities {
  /** Null where the page was rendered without `editable`. */
  editing: EditingCapabilities | null;
  annotation: boolean;
  /** Whether there are pages to turn. A text has them while it is paginated. */
  pages: boolean;
  /** Whether the text can be laid out as pages. */
  pagination: boolean;
  /** Whether a slide show can start. */
  presentation: boolean;
  sheets: boolean;
  search: boolean;
  readAloud: boolean;
  textScale: boolean;
}

export interface EditingCapabilities {
  /** False where the document refuses edits. */
  editable: boolean;
  scope: EditingScope;
  /** The calls of {@link OdrEditing} that this page takes. */
  gestures: EditGesture[];
  /** The calls it would take in the scope `document`, for a host that shows
   * what a wider scope adds. */
  documentGestures: EditGesture[];
  /** The keys {@link OdrEditing.format} takes. */
  formats: FormatKey[];
}

/** The point that stays in place while the zoom changes, in CSS pixels of the
 * window. Left out, the top of the window stays. */
export type ZoomFocus =
  { x: number; y: number } | { clientX: number; clientY: number };

export interface PageInfo {
  /** Stays with the page as others are inserted, moved or removed: the element
   * of a slide or drawing page, or the place of a
   * pdf page in the file. Null for a sheet and a page of a text, and for a
   * slide of a render that is not editable. */
  id: ElementId | null;
  /** In CSS pixels without the zoom. Null where the page has no fixed size and
   * does not show. */
  width: number | null;
  height: number | null;
}

/** A box in CSS pixels of the window. */
export interface ViewportRect {
  x: number;
  y: number;
  left: number;
  top: number;
  right: number;
  bottom: number;
  width: number;
  height: number;
}

/** A place in a file, which zoom and layout do not change. */
export type ReadingPosition = TextPosition | PagePosition;

/** A place in a text document, a text file or an xml file. */
export interface TextPosition {
  /** The UTF-16 units before the line at the top of the window. */
  text: number;
  /** How far into the line, as a fraction of its height, negative where the
   * line starts below the top of the window. 0 when unstated. */
  y?: number;
}

/** A place in any other view. */
export interface PagePosition {
  /** The page, slide or sheet, from 0. 0 in a view without pages. */
  page: number;
  /** How far into the page, as a fraction of its width. Negative left of it. */
  x?: number;
  /** How far into the page, as a fraction of its height. Negative above it. */
  y?: number;
}

export interface TimeoutOptions {
  /** The most to wait, in milliseconds. 30000 when unstated. */
  timeout?: number;
}

export interface PrintOptions extends TimeoutOptions {
  /** The index of the only page to print, such as `getPage()` answers. All
   * when unstated, or where there is no such page, which is then not
   * `complete`. */
  page?: number | null;
  /** Whether `page` stays the only one until `preparePrint` is called again. For
   * a web view that renders again for another paper, as Android's does: it ends
   * each of these prints with an `afterprint`. */
  keep?: boolean;
}

export interface PageChangeDetail {
  /** From 0, null without a current page. */
  page: number | null;
  count: number;
}

export interface PositionReachedDetail {
  reached: boolean;
}

export interface LinkPressDetail {
  /** `link` for an address with `http`, `https`, `mailto` or `tel`, `entry` for
   * a file of an archive. */
  kind: "link" | "entry";
  /** As the page states it. For an entry, where `HtmlConfig` has it: its path
   * in the archive, or a `data:` URL with all of it. Comes from the file, so
   * check it before opening it. */
  href: string;
  /** Whether an entry is to be saved instead of opened. */
  save: boolean;
  /** The file name to save it under, else null. */
  name: string | null;
}

export interface PrintReadyDetail {
  /** False where a part did not load or the time ran out. */
  complete: boolean;
}

export interface SearchChangeDetail {
  /** The hits known by now. */
  count: number;
  /** The index of the selected hit, from 0. -1 for none. */
  current: number;
  /** Whether `count` covers the whole file. */
  complete: boolean;
}

/** `odr.chunks`: the parts of a large file that load as the reader gets
 * near. */
export interface OdrChunks {
  /** Loads every part, without moving the view. Rejects where one fails. */
  loadAll(): Promise<void>;
  /** Loads the part an element is in, without moving the view. Resolves at once
   * where nothing is left to load, and rejects where it fails. */
  load(element: Element): Promise<void>;
}

export interface ChunksLoadedDetail {
  success: boolean;
  /** Why it failed, only where it did. */
  message?: string;
}

/** `odr.fonts`: the fonts the document names. */
export interface OdrFonts {
  /** Resolves to the font families that the document names and no font
   * draws. */
  missing(): Promise<string[]>;
  /** Loads a font for a family, from a url or from its bytes, and draws the
   * text in it. Resolves to false where the font does not load. */
  add(
    family: string,
    source: string | BufferSource,
    descriptors?: FontFaceDescriptors | null,
  ): Promise<boolean>;
}

/** `odr.pagination`: a text document laid out as pages. */
export interface OdrPagination {
  getOptions(): PaginationOptions;
  /** Changes the options given and answers the state after it. An unknown key,
   * or a value that is no boolean, throws a `TypeError`. */
  setOptions(options: Partial<PaginationOptions>): PaginationState;
  getState(): PaginationState;
  /** The pages laid out by now, in order. */
  getPages(): PaginatedPage[];
  /** Lays out all pages anew. */
  refresh(): void;
  /** Runs `change`, which changes the style of the text, and lays the pages out
   * anew around the text the reader is at. */
  restyle(change: () => void): void;
}

export interface PaginationOptions {
  /** Whether the text shows as pages. */
  enabled: boolean;
  /** Whether a page break of the document starts a page. */
  explicitBreaks: boolean;
  /** Whether each page is drawn as a sheet on a backdrop. */
  showPageBorders: boolean;
  /** Whether new pages fade in. */
  animate: boolean;
}

/** How far the layout got. It works ahead of the reader, so the numbers are
 * final only once it is `complete`. */
export interface PaginationState {
  enabled: boolean;
  /** Whether pages show now. A search and a print turn them off for a while. */
  active: boolean;
  /** Whether the text is visible. It is hidden until its first pages fill the
   * window. */
  shown: boolean;
  /** Whether layout work is queued. False once the pages around the reader are
   * done, also where `complete` stays false, and true again when the reader or
   * an edit asks for more. */
  busy: boolean;
  complete: boolean;
  pageCount: number;
  processedBlocks: number;
  totalBlocks: number;
  /** The pages that grew past their size to hold a block. */
  oversizedPages: number;
}

export interface PaginatedPage {
  /** The key of the page style, `root` for the document's own. */
  layout: string;
  /** In CSS pixels at zoom 1. */
  width: number;
  /** In CSS pixels at zoom 1. */
  height: number;
  oversized: boolean;
}

/** `odr.presentation`: a slide show over the page. Fullscreen is the host's. */
export interface OdrPresentation {
  /** Starts at a slide, counted from 0, else at the current page. A hidden
   * slide is skipped. False where there is no slide to show. */
  start(slide?: number): boolean;
  /** Ends the show. False where none runs. */
  stop(): boolean;
  /** Plays the next step, else goes to the next slide. False after the last,
   * and where no show runs. */
  next(): boolean;
  /** Goes a step back, else to the slide before. False before the first, and
   * where no show runs. */
  previous(): boolean;
  /** Null where no show runs. */
  state(): PresentationState | null;
}

export interface PresentationState {
  running: true;
  /** The index of the slide, from 0. */
  slide: number;
  /** The steps of the slide played by now. */
  step: number;
  /** The steps the slide has. */
  steps: number;
}

export type PresentationChangeDetail = PresentationState | { running: false };

/** `odr.readAloud`: the page hands out the text, the host speaks it. */
export interface OdrReadAloud {
  /** Starts at the selection, at the top of the window or at the start of the
   * text. Without a selection, and when unstated, it is the window. The text
   * comes with {@link Odr.onReadAloud}. */
  start(
    from?: "selection" | "view" | "start",
    options?: ReadAloudOptions | null,
  ): true;
  /** Skips to the next utterance, or to the slide that waits. False where
   * nothing is being read, or the start is not found yet. */
  next(): boolean;
  /** Goes back an utterance, also before where reading started. False where
   * nothing is being read, or the start is not found yet. */
  previous(): boolean;
  stop(): void;
  /** Tells that the voice is at a range of an utterance, in UTF-16 units of its
   * text, which the page then highlights. False for an utterance that is not
   * the current one or was edited. */
  progress(id: string, begin: number, end: number): boolean;
  /** Tells that an utterance was spoken to its end. False where it is not the
   * current one. */
  done(id: string): boolean;
  /** The utterance being spoken, null for none. */
  current(): CurrentUtterance | null;
}

export interface ReadAloudOptions {
  /** Whether to read on past the end of a slide. Else it waits for `next`. */
  continuous?: boolean;
}

export interface CurrentUtterance {
  id: string;
  text: string;
}

/** A text to speak after those before it. */
export interface Utterance extends CurrentUtterance {
  /** The language tag the document states, null for none. */
  lang: string | null;
  /** Set where it replaces all that the host still has to speak. */
  flush?: true;
}

/** `odr.sheet`: one sheet of the page. Columns and rows count from 0, as the
 * file has them, also where the reader sorted the rows. */
export interface OdrSheet {
  /** Draws the empty grid past the content, or takes it away. Answers whether
   * it is drawn, which a sheet that is not rendered whole does not take. */
  setGrid(enabled: boolean): boolean;
  hasGrid(): boolean;
  /** The cell at a position, for a merge the one that covers it. Null where the
   * page has none, as in the empty grid. */
  cellAt(column: number, row: number): HTMLTableCellElement | null;
  /** The position of a cell. Null for what is no cell of this sheet. */
  positionOf(cell: Element | null): CellPosition | null;
  /** What is selected, null for nothing. */
  pinned(): PinnedCell | null;
}

export interface CellPosition {
  column: number;
  row: number;
}

export interface PinnedCell {
  /** Null where a whole row is selected. */
  column: number | null;
  /** Null where a whole column is selected. */
  row: number | null;
  /** The cell or the header, null in the empty grid. */
  cell: HTMLTableCellElement | null;
}

/** `odr.editing`: the editor. A call that changes the document works on the
 * selection and answers false where the page refuses, mostly with
 * {@link Odr.onEditRefused}. */
export interface OdrEditing {
  /** Turns editing on. False where the document cannot be edited. */
  enable(): boolean;
  /** Turns editing off. The edits stay. */
  disable(): void;
  isEnabled(): boolean;
  /** Whether `enable` would succeed. */
  isEditable(): boolean;
  /** Sets what an empty text box of a slide or a drawing page shows while
   * editing, "Add text" when `HtmlConfig` states none. An empty string shows
   * nothing. */
  setFramePrompt(text: string): void;
  scope(): EditingScope;
  /** Whether this page has a use for a call. What is selected can still refuse
   * it. */
  supports(gesture: EditGesture): boolean;
  /** The keys that `format` takes in this page, empty for none. */
  formats(): FormatKey[];
  /** The colors the document uses, as `#rrggbb`. */
  documentColors(): string[];

  /** Formats the selection. With nothing selected it formats the word at the
   * caret, else what is typed next. */
  format(style: FormatStyle): boolean;
  /** Turns a property on or off. A mixed selection turns on. At a caret beside a
   * word it waits for what is typed next, and {@link Odr.onSelectionChange}
   * shows it meanwhile. */
  toggle(property: ToggleProperty): boolean;
  /** Moves the selected paragraphs half an inch in, or out with `true`. An item
   * of a list moves by a level. Only in a document that is no spreadsheet. */
  shiftIndent(out?: boolean): boolean;

  /** Takes back the last edit. False where there is none, or where it cannot be
   * taken back while connected. */
  undo(): boolean;
  /** Brings back what `undo` took. False where there is nothing. */
  redo(): boolean;
  /** The edits since the last `committed`, as the JSON text that
   * `Document.edit` takes. */
  getOperations(): string;
  /** Tells that the edits are saved. It empties the list of edits and the undo
   * history. */
  committed(): void;
  /** `getOperations()` and `committed()` in one call, so that nothing the user
   * types in between is lost. The page does not have the edits any more:
   * hand them to `Document.edit` first, and where only the save fails, repeat
   * just the save. */
  takeOperations(): string;

  /** Loads what computes formulas. Resolves to whether the page computes them.
   * Only in an editable spreadsheet. */
  loadFormulas?(): Promise<boolean>;
  /** Changes the options given, on every sheet. An unknown key throws. Only in
   * an editable spreadsheet. */
  setSheetOptions?(options: Partial<SheetOptions> | null): void;
  /** Only in an editable spreadsheet. */
  getSheetOptions?(): SheetOptions;
  /** Inserts as many rows as are selected in a sheet, above them when unstated.
   * In a table of a text, one row at the caret, as `insertTableRow` does. For
   * this call and the next three, `supports` is true in a spreadsheet alone. */
  insertRows(where?: "above" | "below"): boolean;
  /** Removes the selected rows of a sheet, or as `removeTableRow` does. */
  deleteRows(): boolean;
  /** Inserts as many columns as are selected in a sheet, left of them when
   * unstated. In a table of a text, one column at the caret. */
  insertColumns(where?: "left" | "right"): boolean;
  /** Removes the selected columns of a sheet, or as `removeTableColumn`
   * does. */
  deleteColumns(): boolean;
  /** The names of all sheets, in order. Empty where the page does not hold the
   * whole workbook, or is not editable. */
  sheetNames(): string[];
  insertSheet(request?: InsertSheetRequest | null): boolean;
  /** Removes a sheet. The last one stays, and one the file cannot lose. */
  removeSheet(request?: RemoveSheetRequest | null): boolean;
  moveSheet(request: MoveSheetRequest): boolean;

  /** The names of the layouts that `insertSlide` takes by index. Empty where
   * the page inserts no slide. */
  slideLayouts(): string[];
  /** The index of the layout with a title and a content, which a new slide
   * usually has, in whatever language it is named. Null where there is none. */
  usualSlideLayout(): number | null;
  /** The index of the slide that a call without a `page` works on: the selected
   * one while any of it shows, else the one the reader is on. Null outside a
   * presentation. */
  currentSlide(): number | null;
  insertSlide(request?: InsertSlideRequest | null): boolean;
  /** Removes a slide, or several at once. The last one stays. */
  removeSlide(request?: RemoveSlideRequest | null): boolean;
  moveSlide(request: MoveSlideRequest): boolean;
  /** Inserts an empty text box on a slide or a drawing page. Without a place it
   * goes in the middle. */
  insertTextBox(request?: InsertTextBoxRequest | null): boolean;

  /** Whether `insertTable`, `insertComment`, `paste` and in a text
   * `insertImage` have a place to go to: the selection, or the last caret where
   * a control of the host took the selection away. Only in a document that is
   * no spreadsheet, and only while editing. */
  hasCaret(): boolean;
  /** Puts the content of a clipboard in place of the selection, as a paste
   * does. Without `html` it is text alone. Only in a document that is no
   * spreadsheet. */
  paste(request: PasteRequest): boolean;
  /** Inserts a picture, on a slide or a drawing page, or in a text at the
   * caret, see `hasCaret`. */
  insertImage(request: InsertImageRequest): boolean;
  /** Arms a drawing tool, or none with null. Another name throws. A line, and
   * what one pass of the eraser takes, is one undo step. */
  setTool(tool?: DrawingTool | null): boolean;
  /** The tool armed, null for none. */
  getTool(): DrawingTool | null;
  /** Sets what the pen draws with. What is left out stays. False, and nothing
   * changed, for a value it does not take. */
  setPen(style: Partial<PenStyle>): boolean;
  /** Inserts a comment after the selection, dated now. The user edits its text
   * in its popover. Only in a text document. */
  insertComment(request?: InsertCommentRequest | null): boolean;
  /** Inserts a table at the caret, where it splits the paragraph unless it is
   * at its start. Only in a text document, and not in a list, a table or a text
   * box. */
  insertTable(request?: InsertTableRequest | null): boolean;
  /** Removes the table the caret is in, with a frame that holds nothing
   * else. */
  removeTable(): boolean;
  /** Inserts rows above the cell the caret is in, or below. A merged cell they
   * fall into grows over them. */
  insertTableRow(request?: InsertTableLinesRequest | null): boolean;
  /** Removes the rows of the cell the caret is in. Not where they are all the
   * table has, or a merged cell reaches past them. While connected it cannot be
   * taken back. */
  removeTableRow(): boolean;
  /** Inserts columns left of the cell the caret is in, or right. */
  insertTableColumn(request?: InsertTableLinesRequest | null): boolean;
  /** Removes the columns of the cell the caret is in, as `removeTableRow` the
   * rows. */
  removeTableColumn(): boolean;

  /** Sends every edit from now on to a session. False where the page is not
   * editable, or holds edits already. */
  connect(host?: EditHost | null): boolean;
  /** Stops sending. The edits stay in the page. */
  disconnect(): void;
  isConnected(): boolean;
  /** Takes a message of the session, as an object or its JSON text. False where
   * the page cannot take it. It is then disconnected where it no longer matches
   * the session. Throws a `SyntaxError` for text that is no JSON. */
  receive(message: SessionMessage | string): boolean;
  /** The revision of the session this page is at, null where not connected. */
  revision(): number | null;
  /** The other participants. */
  peers(): Peer[];
  /** Keeps the selection of a participant in view, or of none with null. False
   * for a participant this page has not heard of. */
  follow(client?: number | null): boolean;
}

/** How far one edit may reach: within a paragraph or a cell, or all of the
 * document. */
export type EditingScope = "paragraph" | "document";

/** A call of {@link OdrEditing} that {@link OdrEditing.supports} knows. */
export type EditGesture =
  | "format"
  | "toggle"
  | "shiftIndent"
  | "paste"
  | "insertTextBox"
  | "insertImage"
  | "setTool"
  | "insertComment"
  | "insertTable"
  | "removeTable"
  | "insertTableRow"
  | "removeTableRow"
  | "insertTableColumn"
  | "removeTableColumn"
  | "insertSlide"
  | "removeSlide"
  | "moveSlide"
  | "insertRows"
  | "deleteRows"
  | "insertColumns"
  | "deleteColumns"
  | "insertSheet"
  | "removeSheet"
  | "moveSheet";

/** A key of {@link FormatStyle}. */
export type FormatKey =
  | "bold"
  | "italic"
  | "underline"
  | "strikethrough"
  | "highlight"
  | "color"
  | "size"
  | "font"
  | "position"
  | "align"
  | "indent"
  | "list"
  | "level"
  | "listStart"
  | "listLabel"
  | "fill";

/** What {@link OdrEditing.toggle} takes. A sheet takes the first four. */
export type ToggleProperty =
  | "bold"
  | "italic"
  | "underline"
  | "strikethrough"
  | "superscript"
  | "subscript"
  | "orderedList"
  | "unorderedList";

/** What {@link OdrEditing.format} sets, at least one key. A length is a number
 * with `cm`, `mm`, `in`, `pt`, `pc` or `px`, a color `#rrggbb`. A sheet takes
 * the keys that say so. */
export interface FormatStyle {
  /** Also in a sheet. */
  bold?: boolean;
  /** Also in a sheet. */
  italic?: boolean;
  /** Also in a sheet. */
  underline?: boolean;
  /** Also in a sheet. */
  strikethrough?: boolean;
  /** A color, null for none. */
  highlight?: string | null;
  /** A color, null for automatic. Also in a sheet. */
  color?: string | null;
  /** A length above 0, such as `14pt`. Also in a sheet. */
  size?: string;
  /** The name of one font family. */
  font?: string;
  position?: TextPlacement;
  /** Also in a sheet, which takes no `justify`, but null to align by the type
   * of the value. */
  align?: Alignment | null;
  /** The left margin of a paragraph outside a list, a length up to `22in`. */
  indent?: string;
  /** Puts the paragraphs in a list, or takes them out with null. */
  list?: ListType | null;
  /** The level in the list, from 0. */
  level?: number;
  /** The number the first selected item starts at, null to count on. */
  listStart?: number | null;
  /** How the level of the selected items is marked, in all of the list. */
  listLabel?: ListLabel;
  /** The background color of a cell, null for none. Only in a sheet. */
  fill?: string | null;
}

/** The style that all of a selection shows. A key is missing where it differs
 * or does not apply. */
export interface SelectionStyle {
  bold?: boolean;
  italic?: boolean;
  underline?: boolean;
  strikethrough?: boolean;
  /** As `#rrggbb`, null for none. */
  highlight?: string | null;
  /** As `#rrggbb`, null for transparent text. */
  color?: string | null;
  /** In points, such as `14pt`. */
  size?: string | null;
  font?: string;
  position?: TextPlacement;
  /** Null for an alignment without a name here. Only in a sheet. */
  align?: Alignment | null;
  /** The left margin in centimeters, such as `1.27cm`. */
  indent?: string;
  /** Null outside a list. */
  list?: ListType | null;
  /** From 0. */
  level?: number;
  /** The number the item starts the count at, null where it counts on. */
  listStart?: number | null;
  listLabel?: ListLabel | { format: "none" };
  /** Set where the selection starts in a table that takes `insertTableRow` and
   * the like. Only in a text document. */
  table?: true;
  /** As `#rrggbb`, null for none. Only in a sheet. */
  fill?: string | null;
}

export type TextPlacement = "normal" | "super" | "sub";

export type Alignment = "left" | "center" | "right" | "justify";

export type ListType = "ordered" | "unordered";

/** A number in a format, or a bullet: one or more characters. */
export type ListLabel = { format: ListNumberFormat } | { bullet: string };

export type ListNumberFormat =
  | "decimal"
  | "decimal_zero"
  | "letter_lower"
  | "letter_upper"
  | "roman_lower"
  | "roman_upper";

export interface SheetOptions {
  /** Whether a click opens the editor of a cell, as a double click always does.
   * Null opens it on a touch screen only. */
  editOnClick: boolean | null;
  /** Whether the empty grid past the content is drawn. */
  grid: boolean;
}

export interface InsertSheetRequest {
  /** Where to put it, from 0. After the current sheet when unstated. */
  index?: number;
  /** At most 31 characters, and not the name of another sheet. A numbered name
   * when unstated. */
  name?: string;
}

export interface RemoveSheetRequest {
  /** From 0, the current sheet when unstated. */
  sheet?: number;
}

export interface MoveSheetRequest {
  /** From 0, the current sheet when unstated. */
  sheet?: number;
  /** The index it ends at. */
  index: number;
}

export interface InsertSlideRequest {
  /** An index into {@link OdrEditing.slideLayouts}, 0 when unstated. */
  layout?: number;
  /** Where to put it, from 0. After the current slide when unstated. */
  index?: number;
}

export interface RemoveSlideRequest {
  /** The index of the slide, or of several. The current one when unstated. */
  page?: number | number[];
}

/** Exactly one of `index` and `by` is needed. */
export interface MoveSlideRequest {
  /** The index of the slide, or of several, which land together in the order
   * they are in. The current one when unstated. */
  page?: number | number[];
  /** The index it ends at, or the first of several. */
  index?: number;
  /** How many places to move it, or the first of several, negative towards the
   * first slide. */
  by?: number;
}

/** The place and size are lengths such as `2.5cm`: all four, or none. */
export interface InsertTextBoxRequest {
  /** The index of the page, the current one when unstated. */
  page?: number;
  x?: string;
  y?: string;
  width?: string;
  height?: string;
}

export interface PasteRequest {
  /** Its lines become paragraphs. */
  text: string;
  /** The same with its formatting. A text document takes tables and pictures
   * too, but no picture that is only a web address: nothing is loaded. */
  html?: string;
}

export interface InsertImageRequest {
  /** The file as base64, at most 10 MiB of it decoded. */
  data: string;
  type: "image/png" | "image/jpeg" | "image/gif";
  /** A length such as `2.5cm`. Without it and `height`, the picture has the
   * size of the file at 96 pixels to an inch, no wider than the text and no
   * larger than the page. With only one of them, the other follows from the
   * proportions of the file. */
  width?: string;
  /** A length such as `2.5cm`, see `width`. */
  height?: string;
  /** The index of the slide or drawing page, the current one when unstated. */
  page?: number;
  /** A length on the page. In the middle when unstated. */
  x?: string;
  /** A length on the page. In the middle when unstated. */
  y?: string;
}

/** The pen draws on the page. The eraser takes each line it touches whole. */
export type DrawingTool = "pen" | "eraser";

export interface DrawingToolChangeDetail {
  /** Null for none. */
  tool: DrawingTool | null;
}

export interface PenStyle {
  /** As `#rrggbb`, `#1a73e8` at first. */
  color: string;
  /** A length from 1/12700pt to 1584pt, `2pt` at first. */
  width: string;
}

export interface InsertCommentRequest {
  /** One line: a line break or a tab becomes a space. Empty when unstated. */
  text?: string;
  /** Empty when unstated. */
  author?: string;
}

export interface InsertTableRequest {
  /** 1 to 1000, 2 when unstated. */
  rows?: number;
  /** 1 to 63, 2 when unstated. */
  columns?: number;
}

export interface InsertTableLinesRequest {
  /** 1 when unstated. */
  count?: number;
  /** Whether to insert below or right of the cell. */
  after?: boolean;
}

export interface EditModeChangeDetail {
  editing: boolean;
  /** Whether the document can be edited. */
  editable: boolean;
  /** Why `enable` was refused, null where nothing was. */
  reason: "readOnly" | null;
  /** The `ErrorCode` of the reason, 0 without one. */
  code: number;
  /** English, for a log. Empty without a reason. */
  message: string;
}

export interface EditChangeDetail {
  /** Whether there are edits to save. */
  dirty: boolean;
  /** The number of operations to save, not of edits. */
  operations: number;
  canUndo: boolean;
  canRedo: boolean;
}

/** Why the page did not take an edit:
 *
 * - `readOnly`: the document cannot be edited, or editing is off.
 * - `outOfScope`: the edit reaches past {@link OdrEditing.scope}.
 * - `unsupportedEdit`: the page or the file does not take it, or a value is
 *   wrong, or the session refused it.
 * - `range`: the selection is in no place for it.
 * - `lastPage`: the last slide stays.
 * - `formula`: the cell holds a formula and the page computes none.
 * - `rich`: the cell holds more than text, such as a link.
 * - `array`: the cell is part of an array formula.
 * - `formulaInput`: a formula was typed and the page computes none.
 * - `formulaInvalid`: the typed formula does not parse.
 * - `sheetCut`: the page does not show the whole sheet.
 * - `EditConflict`: another participant changed the same, so the edit was taken
 *   back. */
export type EditRefusedReason =
  | "readOnly"
  | "outOfScope"
  | "unsupportedEdit"
  | "range"
  | "lastPage"
  | "formula"
  | "rich"
  | "array"
  | "formulaInput"
  | "formulaInvalid"
  | "sheetCut"
  | "EditConflict";

/** A refused edit. Past the first three, a member is there only where it says
 * something of the edit. One that repeats the request holds what was passed. */
export interface EditRefusedDetail {
  reason: EditRefusedReason;
  /** The `ErrorCode` of the reason, for the host's own wording. */
  code: number;
  /** English, for a log. */
  message: string;
  /** The text the edit was in, null outside every one. */
  id?: ElementId | null;
  /** The index of the sheet, null where a new one was refused. */
  sheet?: number | null;
  /** The column of the cell, or where columns were to change. */
  column?: number | null;
  /** The row of the cell, or where rows were to change. */
  row?: number | null;
  /** The columns of the whole sheet with `sheetCut`, else those requested. */
  columns?: number;
  /** The rows of the whole sheet with `sheetCut`, or those requested. For rows
   * or columns in a table, whether it was about rows. */
  rows?: number | boolean;
  /** The rows or columns requested. */
  count?: number;
  /** The layout requested. */
  layout?: number;
  /** The slide or page requested, the lowest of several, null for the current
   * one. */
  page?: number | null;
  /** The index requested for a slide. */
  index?: number | null;
  /** The places requested for a slide. */
  by?: number;
  /** The type of the picture. */
  type?: string | null;
  /** The drawing tool requested. */
  tool?: DrawingTool;
  /** The `id` of the transaction that was taken back. */
  transaction?: number;
  /** What the session or the conflict gave as the reason. */
  detail?: unknown;
}

export interface CellsStaleDetail {
  /** The index of the sheet. */
  sheet: number;
  /** All outdated cells of the sheet, empty once none is left. */
  cells: CellPosition[];
}

/** Names an element of the document: a number from the render, or text for one
 * that an edit created. */
export type ElementId = number | string;

/** What {@link OdrEditing.connect} takes. */
export interface EditHost {
  /** Gets every message to the session. Without it they go to
   * {@link Odr.onTransaction} and {@link Odr.onPresence}. */
  submit?: (message: TransactionMessage | PresenceMessage) => void;
  /** The number of this participant in the session, 0 when unstated. */
  client?: number;
  /** The revision the page was rendered at, 0 when unstated. */
  revision?: number;
}

/** One change of the document. The members past `op` depend on it and on the
 * version of the library, so a host only passes it on. */
export interface EditOperation {
  op: string;
  [field: string]: unknown;
}

/** An edit for the session. The page sends the next one after an `ack` or a
 * `refuse` with this `id`. */
export interface TransactionMessage {
  type: "transaction";
  client: number;
  id: number;
  /** The revision the edit was made at. */
  base: number;
  version: 3;
  ops: EditOperation[];
}

/** The selection of this participant, for the others. */
export interface PresenceMessage {
  type: "presence";
  client: number;
  /** Grows with each message. */
  seq: number;
  /** The revision the selection was taken at. */
  base: number;
  /** Null for none. */
  selection: EditSelection | null;
}

/** What {@link OdrEditing.receive} takes from the session. */
export type SessionMessage =
  | AckMessage
  | RefuseMessage
  | RemoteTransactionMessage
  | RemotePresenceMessage
  | PeerLeftMessage;

/** The session took the transaction `id`. */
export interface AckMessage {
  type: "ack";
  id: number;
  /** The revision after it. */
  revision: number;
}

/** The session refused the transaction `id`. The page takes it back, and all
 * edits after it. */
export interface RefuseMessage {
  type: "refuse";
  id: number;
  /** Handed on as `detail` of {@link Odr.onEditRefused}. */
  reason?: unknown;
}

/** An edit of another participant. */
export interface RemoteTransactionMessage {
  type: "transaction";
  /** The revision after it. */
  revision: number;
  ops: EditOperation[];
  /** Who made it. Moves the caret the page shows for them. */
  client?: number;
}

/** Where another participant is. */
export interface RemotePresenceMessage {
  type: "presence";
  client: number;
  seq: number;
  base: number;
  selection: EditSelection;
  name?: string;
  /** A CSS color. The page picks one when unstated. */
  color?: string;
}

/** Another participant left, or has no selection. */
export interface PeerLeftMessage {
  type: "presence";
  client: number;
  selection: null;
  seq?: number;
  base?: number;
  name?: string;
  color?: string;
}

/** Another participant, as {@link OdrEditing.peers} answers. */
export interface Peer {
  client: number;
  /** Empty where the host gave none. */
  name: string;
  /** A CSS color. */
  color: string;
  /** Where they are now, null where the page cannot tell. */
  selection: EditSelection | null;
}

/** A selection in a document, a slide, a text file or a sheet. */
export type EditSelection =
  | TextSelection
  | FrameSelection
  | SlideSelection
  | FileTextSelection
  | CellSelection;

/** Text of a document. */
export interface TextSelection {
  ranges: SelectionRange<ElementPoint>[];
}

/** A picture or a text box selected whole. */
export interface FrameSelection {
  frame: ElementId;
}

/** A slide or a drawing page, with what is selected on it. */
export interface SlideSelection {
  slide: ElementId;
  ranges?: SelectionRange<ElementPoint>[];
  frame?: ElementId;
}

/** Text of a text file. */
export interface FileTextSelection {
  ranges: SelectionRange<TextOffset>[];
}

/** Cells of a sheet. */
export interface CellSelection {
  /** The index of the sheet. */
  sheet: number;
  ranges: SelectionRange<CellPosition>[];
  /** Whether the editor of the cell is open. */
  editing: boolean;
}

/** From where the selection began to where it ends. Both are equal for a
 * caret. */
export interface SelectionRange<Point> {
  anchor: Point;
  focus: Point;
}

export interface ElementPoint {
  element: ElementId;
  /** In UTF-16 units of the element's text. */
  offset: number;
}

export interface TextOffset {
  /** In UTF-16 units of the whole file, a line break counting as one. */
  offset: number;
}

/** `odr.annotation`: marks on a pdf, and changes to its pages. All of it is
 * pending until the host saves {@link OdrAnnotation.getAnnotations}. */
export interface OdrAnnotation {
  /** Arms a tool, or none with null. Throws for an unknown name, and for
   * `stamp` while no stamp is set. */
  setTool(tool: AnnotationTool | null): void;
  /** The tool armed, null for none. */
  getTool(): AnnotationTool | null;
  /** What a tool button does: marks the selected text once, else arms the tool,
   * or disarms it where it is armed. Answers the tool then armed. Throws as
   * `setTool` does. */
  press(
    tool: AnnotationTool | null,
    style?: AnnotationStyle | null,
  ): AnnotationTool | null;
  /** What a color button of a tool does: marks the selected text once, else
   * sets the style where the tool is armed. Answers the tool then armed. */
  recolor(
    tool: AnnotationTool | null,
    style?: AnnotationStyle | null,
  ): AnnotationTool | null;
  /** Sets the color of the marks to come. Throws for less than three
   * numbers. */
  setColor(color: AnnotationColor): void;
  /** Sets the width of the ink to come, in points. Throws for what is no number
   * or below 0. */
  setWidth(width: number): void;
  /** Sets what the `stamp` tool places, such as a signature, as ink in the color
   * and width set. Null takes it away, and disarms `stamp`. Throws for a stamp
   * without strokes, or with a stroke that is no list of x, y pairs. */
  setStamp(stamp: Stamp | null): void;
  /** Changes the options given. An unknown key throws. */
  setOptions(options: Partial<AnnotationOptions> | null): void;
  getOptions(): AnnotationOptions;
  /** Marks the selected text with the armed tool and keeps the selection. False
   * where nothing was marked. */
  mark(): boolean;
  /** The pending marks, newest last. The file's own are not in it. */
  list(): Annotation[];
  /** Removes a pending mark by its `id`. */
  remove(id: number): void;
  /** Takes back the last change, to a mark or a page, a removed or erased mark
   * too. Does nothing while the reader draws. */
  undo(): void;
  /** Brings back what `undo` took, until anything else changes. Does nothing
   * while the reader draws. */
  redo(): void;
  /** Drops all that is pending. `undo` does not bring it back. */
  clear(): void;
  /** The pages of the document as they are to be saved, in order. */
  getPages(): (KeptPage | BlankPage)[];
  /** Removes a page, or several at once, by index in `getPages`. False where
   * the page refuses, see {@link Odr.onAnnotationRefused}. Throws a
   * `RangeError` for no such page. */
  removePage(index: number | number[]): boolean;
  /** Moves a page to the index `to`. Several land together, in the order they
   * are in, the first of them at `to`. False where they are there already, or
   * the page refuses. Throws a `RangeError` for no such page or place. */
  movePage(index: number | number[], to: number): boolean;
  /** Turns a page, or several, clockwise, by 90 degrees when unstated. False
   * for a full turn, or where the page refuses. Throws a `RangeError` for no
   * such page, or degrees that are no multiple of 90. */
  rotatePage(index: number | number[], degrees?: number): boolean;
  /** Inserts a blank page at an index, in the size of the page before. False
   * where the page refuses. Throws a `RangeError` past the end. */
  insertPage(index: number): boolean;
  /** Puts a copy of a page, or of several, at the index `to`, behind the last
   * of them when unstated. A copy shows the marks of its page, and cannot be
   * marked itself before it is saved. False where the page refuses. Throws a
   * `RangeError` for no such page or place. */
  copyPage(index: number | number[], to?: number): boolean;
  /** Inserts pages of another pdf at an index. They cannot be marked before
   * they are saved. False where the page refuses. Throws a `RangeError` past
   * the end or for no such page, and an `Error` for html it cannot show. */
  insertPages(index: number, from: OtherPdf): boolean;
  /** All that is pending, as the JSON text that `PdfFile.annotate` and
   * `PdfFile.exportPages` take. With an index in `getPages`, or several, only
   * those pages with their marks, for `exportPages` to write as a new file.
   * Throws a `RangeError` for no such page. */
  getAnnotations(pages?: number | number[] | null): string;
}

/** What marks selected text. */
export type MarkupType = "highlight" | "underline" | "strikeOut" | "squiggly";

/** The first four mark text. `ink` draws. `stamp` places the stamp set where the
 * reader taps, or as large as they drag, and is then disarmed. A tap on a placed
 * stamp, also of a file saved before, shows handles to move and size it.
 * `eraser` takes each mark it touches whole. */
export type AnnotationTool = MarkupType | "ink" | "stamp" | "eraser";

/** Red, green and blue, each from 0 to 1, as DeviceRGB. */
export type AnnotationColor = [number, number, number];

export interface AnnotationStyle {
  color?: AnnotationColor;
  /** The width of the ink, in points. */
  width?: number;
}

export interface Stamp {
  /** Each stroke is `[x0, y0, x1, y1, ...]`, y pointing down, in any unit: only
   * the proportions count. */
  strokes: number[][];
}

export interface AnnotationOptions {
  /** Whether an armed tool marks text as soon as it is selected. */
  markOnSelection: boolean;
  /** The pointer types that draw, such as `pen`. Null for all. */
  inkPointerTypes: string[] | null;
  /** The CSS `touch-action` of a page while a tool draws. */
  touchAction: string;
  /** The CSS `overscroll-behavior` while a tool draws. */
  overscrollBehavior: string;
  /** How wide the eraser reaches, in points. */
  eraserWidth: number;
  /** The width of a stamp placed by a tap, in points. */
  stampWidth: number;
}

/** A pending mark. Its coordinates are points from the top left corner of the
 * page as rendered, y pointing down. */
export type Annotation = MarkupAnnotation | InkAnnotation;

export interface MarkupAnnotation {
  id: number;
  /** The index of the page in the file. */
  page: number;
  type: MarkupType;
  /** The left, top, right and bottom of each box. */
  boxes: [number, number, number, number][];
  color: AnnotationColor;
}

export interface InkAnnotation {
  id: number;
  /** The index of the page in the file. */
  page: number;
  type: "ink";
  /** Set where it is a stamp. */
  stamp?: true;
  /** Each stroke is `[x0, y0, x1, y1, ...]`. */
  strokes: number[][];
  color: AnnotationColor;
  /** In points. */
  width: number;
}

/** Another pdf, to insert pages of. */
export interface OtherPdf {
  /** A name the host picks. It passes the pdf under this name, in the `sources`
   * of `PdfFile.annotate` or `PdfFile.exportPages`, along with the text of
   * `getAnnotations`. */
  source: string;
  /** The pdf as core renders it with `HtmlConfig.fragment`, a `nameSuffix` of
   * its own and without `lazyLoading`. Can be left out once it was given for
   * this `source`, until `clear`. */
  html?: string;
  /** The pages to insert, by index in that pdf. All when unstated. */
  pages?: number[];
}

/** A page of the file, or with `source` of another. */
export interface KeptPage {
  /** The name of the other pdf, as given to `insertPages`. */
  source?: string;
  /** Its index in the file. */
  page: number;
  /** The degrees it was turned by here, clockwise. Not reduced to one turn. */
  rotate: number;
}

/** A page inserted here. */
export interface BlankPage {
  blank: true;
  /** The degrees it was turned by here, clockwise. Not reduced to one turn. */
  rotate: number;
}

export interface AnnotationChangeDetail {
  /** The pending changes: marks, erased marks of the file and page changes. */
  count: number;
  canUndo: boolean;
  canRedo: boolean;
}

export interface AnnotationRefusedDetail {
  /** `lastPage`: the last page of the file stays. `partialDocument`: the view
   * shows only some pages of the file. */
  reason: "lastPage" | "partialDocument";
  /** The index passed, the lowest of several. */
  page: number;
}

export interface AnnotationToolChangeDetail {
  /** Null for none. */
  tool: AnnotationTool | null;
}
