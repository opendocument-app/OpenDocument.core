// `window.odr`: what a page offers its host, `page-api.d.ts`, and `Parts`: what
// the bundles share beside it, which is no API.

import type {
  CellPosition,
  CellsStaleDetail,
  EditGesture,
  EditingScope,
  EditRefusedDetail,
  EditRefusedReason,
  EditSelection,
  ElementId,
  FormatKey,
  OdrCallbacks,
  OdrChunks,
  OdrEditing,
  OdrPage,
  OdrSheet,
  PageChangeDetail,
  PaginationState,
  PenStyle,
  PinnedCell,
  SelectionStyle,
} from "../page-api";
import { Registry } from "./lifecycle.ts";
import type { Context, Feature } from "./lifecycle.ts";

type Mutable<T> = { -readonly [K in keyof T]: T[K] };

/// An operation, whose fields its `op` decides.
export type Op = { op: string; [field: string]: any };

/// A DOM point, as `Range` takes it.
export type Boundary = [container: Node, offset: number];

// --------------------------------------------------------------- viewport

export interface PendingChunk {
  chunk: HTMLElement;
  text: string | null;
  folded: boolean;
}

export interface Chunks {
  /// Lays out the chunk that holds @p element, so it can be measured and
  /// scrolled to, which no place held before undoes. Under `single`, its page
  /// becomes the one shown.
  show(element: Element): void;
  /// Loads the chunk @p element is, or is in, without showing it. Resolves once
  /// its script has filled it, at once where there is nothing to load.
  load(element: Element): Promise<void>;
  pending(then: (chunks: PendingChunk[]) => void): void;
  /// Watches a chunk that a script added, as the view writes them.
  observe(chunk: HTMLElement): void;
}

/// What the script of a chunk calls, which core writes.
export interface ChunkScripts {
  fill(index: number | string, html: string): void;
  text(byKey: Record<string, string>): void;
}

// ----------------------------------------------------------------- search

export interface WalkerOptions {
  reject?: ((element: Element) => boolean) | null;
  atom?: ((element: Element) => string | null) | null;
}

export interface BlockPiece {
  node: Node;
  begin: number;
  end: number;
}

export interface Block {
  text: string;
  pieces: BlockPiece[];
}

// ---------------------------------------------------------- document view

export interface TextMapEntry {
  node: Node;
  start: number;
  end: number;
}

export interface TextMap {
  root: Node;
  entries: TextMapEntry[];
  length: number;
}

/// What of the source a fragment shows.
export interface Mapping {
  source: Element;
  start: number;
  end: number;
}

/// A place in the source: an offset into the text of an element, or a DOM
/// point where no element is addressed.
export type SourcePoint =
  | {
      element: Element;
      offset: number;
      affinity?: Affinity | null;
      node?: undefined;
    }
  | { node: Node; offset: number; element?: undefined; affinity?: undefined };
export type Affinity = "upstream" | "downstream";

export interface SourceSelection {
  anchor: SourcePoint;
  focus: SourcePoint;
  /// The element selected whole.
  whole?: Element;
}

/// The pages a document view draws into: `pagination`.
export interface Projection {
  active(): boolean;
  point(point: SourcePoint): Boundary | null;
  shownAt(element: Element | null, offset?: number): Element | null;
  update(records: MutationRecord[], selection: SourceSelection | null): void;
  pause(): void;
}

export interface DocumentView {
  readonly source: HTMLElement;
  active(): boolean;
  textMap(node: Node): TextMap;
  boundary(map: TextMap, offset: number): Boundary;
  range(map: TextMap, start: number, end: number): Range;
  offsetIn(root: Node, node: Node, offset: number): number;
  bind<T extends Element>(
    view: T,
    original: Element,
    start: number,
    end: number,
  ): T;
  mapping(node: Node): Mapping | undefined;
  sourcePoint(
    node: Node | null,
    offset: number,
    affinity?: Affinity | null,
  ): SourcePoint | null;
  sourceBoundary(point: SourcePoint | null): Boundary | null;
  viewPoint(point: SourcePoint): Boundary | null;
  capture(): SourceSelection | null;
  restore(selection: SourceSelection | null): void;
  connect(projection: Projection): void;
  begin(): void;
  end(): void;
  discardRecords(): void;
  select(range: Range | StaticRange): void;
  selectWhole(element: Element): void;
  shown(element: Element | null | undefined): Element | null;
  shownAt(element: Element | null, offset?: number): Element | null;
  inputRange<T extends Range | StaticRange>(range: T): T | Range | null;
  /// The source's point for a caret in a page beside the runs, null for any
  /// other range.
  caretBeside(range: Range): Range | null;
  selectInFragment(run: Element, start: number, end: number): boolean;
  compositionStart(): boolean;
  compositionSync(): void;
  isComposing(): boolean;
  compositionEnd(settled?: boolean): void;
  /// The text editor's, where there is one.
  finishComposition?(): void;
}

// ----------------------------------------------------------- remote marks

export type Edge = "top" | "bottom" | "left" | "right";

export interface ScreenRect {
  left: number;
  top: number;
  width: number;
  height: number;
}

/// A box that is no element: `rect` answers null where it shows nowhere.
export interface OutlineBox {
  nodeType?: undefined;
  rect(): ScreenRect | null;
  fill?: boolean;
  dashed?: boolean;
}

/// Where a mark shows. See `remote-marks.ts`.
export interface ShownSelection {
  ranges?: Range[];
  caret?: Range | null;
  boxes?: (Element | OutlineBox)[];
  target?: Element | null;
  away?: Edge | null;
}

export interface Mark {
  color: string;
  label?: string;
  where?: string;
  resolve(): ShownSelection | null;
  reveal?: (() => void) | null;
}

export interface RemoteMarks {
  set(key: string, mark: Mark): void;
  remove(key: string): void;
  keys(): string[];
}

// ---------------------------------------------------------------- editing

export type Refusal = Omit<EditRefusedDetail, "reason" | "code" | "message">;

/// `conflict` is the reason the session would refuse the ops for.
export type TransformResult =
  { ops: Op[]; conflict?: undefined } | { conflict: string; ops?: undefined };

/// `ops` rewritten to run after `applied`; null where that has none.
export type Transform = (
  ops: Op[],
  applied: Op[],
  appliedFirst: boolean,
) => TransformResult | null;

export interface RebaseEvent {
  transaction: number;
  ops: Op[];
  transform: Transform;
}

export interface SentLog {
  clear(): void;
  remember(transaction: number | null, ops: Op[], takeBack: () => void): void;
  inserted(id: string | null): boolean;
  acknowledged(transaction: number): void;
  rebase(event: RebaseEvent): void;
  inverses(transactions: number[]): Op[] | null;
  rollback(transactions: number[]): boolean;
}

export interface TextDifference {
  offset: number;
  deleted: string;
  inserted: string;
}

/// A line of the pen: `points` is `[x0, y0, x1, y1, ...]` in points from its
/// layer's corner.
export interface Stroke extends PenStyle {
  points: number[];
}

/// Where the lines of the pen go. See `editing/pen.ts`.
export interface Strokes {
  offered(scope: EditingScope): boolean;
  ready(detail: Refusal): boolean;
  layerAt(event: MouseEvent): HTMLElement | null;
  insert(layer: HTMLElement, stroke: Stroke): void;
  erase(frames: HTMLElement[]): void;
}

type Gestures = {
  [K in Exclude<EditGesture, "setTool">]?: OdrEditing[K];
};

/// What a format's editor hands to `Editing.attach`. `supports` says which of its
/// gestures the document has no use for.
export interface Editor extends Gestures {
  operations(): Op[];
  /// The edit still open, which a save takes too.
  pending?(): Op[];
  supports?(gesture: EditGesture, scope: EditingScope): boolean;
  formats?(): FormatKey[];
  enable?(): void;
  disable?(): void;
  finish?(): void;
  settle?(): void;
  committed?(): void;
  canUndo?(): boolean;
  canRedo?(): boolean;
  undo?(): boolean;
  redo?(): boolean;
  connect?(client: number): void;
  disconnect?(): void;
  acknowledged?(transaction: number): void;
  applyRemote?(ops: Op[]): boolean;
  rebase?(event: RebaseEvent): void;
  rollback?(transactions: number[]): boolean;
  presence?(): EditSelection | null;
  precedes?(points: [Point, Point]): boolean;
  resolveSelection?(selection: EditSelection): ShownSelection | null;
  currentSlide?(): number | null;
  hasCaret?(): boolean;
  strokes?: Strokes;
}

/// A place as a selection travels.
export interface Point {
  element: ElementId;
  offset: number;
}

/// What a formula reads of a cell, and what it computes.
export type FormulaResult =
  | { type: "empty" }
  | { type: "number"; number: number }
  | { type: "string" | "error"; text: string }
  | { type: "boolean"; boolean: boolean };

/// An absent key keeps the default of `formula::Settings`.
export interface FormulaSettings {
  dialect?: "libreoffice" | "excel";
  caseSensitive?: boolean;
  wildcards?: boolean;
  regularExpressions?: boolean;
  wholeCell?: boolean;
  epoch?: 1900 | 1904;
  nullDate?: number;
  nullYear?: number;
  booleanWord?: boolean;
  /// In days since 1899-12-30, local time.
  now?: number;
  /// The page's own, which the module does not read.
  iteration?: { steps: number; difference: number };
}

/// A name of the workbook, `sheet` null for one of the whole document.
export interface FormulaName {
  name: string;
  sheet: number | null;
  expression: string | null;
}

/// The cells an evaluation reads; null where the page cannot tell.
export interface FormulaSource {
  name(name: string, sheet: number): string | null;
  sheet(name: string): number | null;
  cell(sheet: number, column: number, row: number): FormulaResult | null;
  extent(sheet: number): SheetExtent;
}

/// A formula cell the module computes, over `array` where it is an array
/// formula.
export interface FormulaCell {
  column: number;
  row: number;
  formula: string | null;
  array: { columns: number; rows: number } | null;
}

/// The page's wasm module, `wasm/page/odr_page.cpp`.
export interface PageModule {
  /// What the first @p wanted of @p cells put in their cells, row by row;
  /// another one computes only where a formula reads it.
  recalculate(
    cells: FormulaCell[],
    wanted: number,
    syntax: string,
    sheet: number,
    settings: FormulaSettings,
    source: FormulaSource,
  ): (FormulaResult | null)[][];
  format(
    number: number,
    code: string,
    locale: string,
    from1904: boolean,
  ): string | null;
  category(code: string): "number" | "date" | "time" | null;
  serial(days: number, settings: FormulaSettings): number;
  days(serial: number, settings: FormulaSettings): number;
  toFile(input: string, syntax: string, locale: string): string | null;
  toInput(expression: string, syntax: string, locale: string): string | null;
  reads(
    expression: string,
    syntax: string,
    sheet: number,
    sheetName: string,
    names: FormulaName[],
  ): string | null;
  move(
    expression: string,
    syntax: string,
    sheetName: string,
    op: Op,
    own: string | null,
  ): string | null;
  booleanWords(
    locale: string,
    shownTrue: string,
    shownFalse: string,
  ): [string, string];
  /// `ops` and `applied` as JSON.
  transform(
    ops: string,
    applied: string,
    appliedFirst: boolean,
  ): TransformResult | null;
  /// `position` and `ops` as JSON. Answers a position of the same shape.
  transformPosition(
    position: string,
    ops: string,
    movesWithInsert: boolean,
  ): any;
}

export interface Editing {
  /// Every one there is.
  readonly gestures: readonly EditGesture[];
  /// `odr.editing.supports` in @p scope.
  supportsIn(gesture: EditGesture, scope: EditingScope): boolean;
  /// Throws where the document has an editor.
  attach(editor: Editor): void;
  sentLog(
    invert: (op: Op) => Op | null,
    apply: (ops: Op[]) => boolean,
  ): SentLog;
  inverseOf(ops: Op[], invert: (op: Op) => Op | null): Op[] | null;
  insertedText(event: InputEvent): string;
  automaticColor(node: Element): string;
  textDifference(before: string, after: string): TextDifference;
  characterOffset(text: string, offset: number, direction: number): number;
  strokeFrame(stroke: Stroke): HTMLElement;
  selectionChanged(style: SelectionStyle): void;
  selectionMoved(): void;
  refuse(reason: EditRefusedReason, detail: Refusal | null): void;
  stale(detail: CellsStaleDetail): void;
  changed(): void;
  hasModule(): boolean;
  module(): Promise<PageModule> | null;
  submit(ops: Op[]): number | null;
  /// These are the sheet editor's.
  lockAt?(column: number, row: number): EditRefusedReason | null;
  refuseAt?(column: number, row: number): boolean;
  editAt?(column: number, row: number): boolean;
}

// ----------------------------------------------------------------- sheets

/// What a cell shows, shaped the way an op states a value.
export type CellValue =
  | { type: "empty"; number?: undefined; text?: undefined }
  | { type: "string" | "error"; number?: undefined; text: string }
  | {
      type: "number" | "date" | "time" | "boolean";
      number: number;
      text: string;
    };

export interface SheetExtent {
  columns: number;
  rows: number;
}

export interface SheetSelection {
  columns: [number, number];
  rows: [number, number];
  /// Null where a whole row or column is selected.
  focus: CellPosition | null;
}

export interface SelectedCell extends CellPosition {
  cell: HTMLTableCellElement;
}

/// Rows next to each other.
export interface RowRun {
  index: number;
  count: number;
}

export interface TakenRows {
  index: number;
  rows: HTMLTableRowElement[];
}

export interface ColumnSlice {
  widths: string[];
  headers: HTMLTableCellElement[];
  cells: { tr: HTMLTableRowElement; tds: HTMLTableCellElement[] }[];
}

/// The rows and columns made for a cell of the grid past the content.
export interface MadeCells {
  columnsAt: number;
  columns: ColumnSlice | null;
  columnCount: number;
  rowsAt: number;
  rows: HTMLTableRowElement[] | null;
  rowCount: number;
}

/// One sheet, which the editor beside `spreadsheet` works on.
export interface Sheet extends OdrSheet {
  readonly element: HTMLElement;
  refresh(): void;
  pin(position: CellPosition | null): boolean;
  pinned(): PinnedCell | null;
  lower(): void;
  /// The cells in columns @p columns, `[first, last]`, of @p rows once each.
  cellsIn(columns: [number, number], rows: number[]): SelectedCell[];
  /// What a cell shows, as `setCell` states it.
  valueAt(column: number, row: number): CellValue | null;
  /// What a cell shows, as a formula reads it.
  shownAt(column: number, row: number): CellValue | null;
  formulaAt(column: number, row: number): string | null;
  showValue(column: number, row: number, value: CellValue): boolean;
  reflowRows(rows: number[]): void;
  together(work: () => void): void;
  selection(): SheetSelection | null;
  extendTo(position: CellPosition): boolean;
  rectOf(columns: [number, number], rows: [number, number]): ScreenRect | null;
  selectedCells(): SelectedCell[];
  selectedRows(): number[];
  rowBeside(row: number, by: number): number;
  insertRows(
    row: number,
    count: number,
    after?: boolean,
  ): HTMLTableRowElement[] | null;
  deleteRows(row: number, count: number): HTMLTableRowElement[] | null;
  restoreRows(row: number, rows: HTMLTableRowElement[], after?: boolean): void;
  deleteRuns(runs: RowRun[]): TakenRows[] | null;
  restoreRuns(runs: TakenRows[], after?: boolean): void;
  insertColumns(
    column: number,
    count: number,
    width?: string,
  ): ColumnSlice | null;
  deleteColumns(column: number, count: number): ColumnSlice | null;
  restoreColumns(column: number, slice: ColumnSlice): void;
  goToCell(column: number, row: number): boolean;
  inGrid(column: number, row: number): boolean;
  extent(): SheetExtent;
  /// The extent of the whole sheet, null where the page shows all of it.
  cut(): SheetExtent | null;
  materialize(column: number, row: number): MadeCells | null;
  unmaterialize(made: MadeCells): void;
  rematerialize(made: MadeCells): void;
}

export interface Sheets {
  /// In the order of the page.
  readonly all: Sheet[];
  /// Takes the sheets the page holds now, and binds a new one.
  follow(): void;
  of(element: Element): Sheet | null;
  /// The one `odr.sheet` answers for, null on a page without any.
  current(): Sheet | null;
  /// Makes the sheet @p element is the current one.
  activate(element: Element): void;
}

// ------------------------------------------------------------------- page

export type KeyClass = "navigation" | "shortcuts";

/// A member of another bundle is there only where the page carries that one.
/// An editor always has `editing`, whose bundle runs ahead of it.
export interface Page extends Mutable<
  Omit<OdrPage, "chunks" | "create" | "editing" | "sheet">
> {
  chunks: OdrChunks & Partial<ChunkScripts>;
  /// Of `window.odr` alone.
  create?: OdrPage["create"];
  editing: OdrEditing;
  readonly sheet?: OdrSheet;
  /// `HtmlConfig` states these, ahead of the scripts.
  hostOrigin?: string;
  hostMessageHandler?: string;
  errorCodes: Record<string, number>;
}

/// What the features share beside the API. A member is there only where the
/// page carries its feature.
export interface Parts {
  /// Folds a text as a search does.
  fold?(text: string): string;
  chunks?: Chunks;
  chunkScripts?: ChunkScripts;
  documentView?: DocumentView;
  editing: Editing;
  remoteMarks?: RemoteMarks;
  sheets?: Sheets;
}

/// What the features tell each other, on the root or on an element in it.
export interface PageEvents {
  "odr-chunk-filled": CustomEvent<null>;
  "odr-chunk-near": CustomEvent<null>;
  "odr-page-change": CustomEvent<PageChangeDetail>;
  /// The page to turn to once it is laid out, -1 for none.
  "odr-page-wanted": CustomEvent<{ page: number }>;
  "odr-page-print": CustomEvent<{ page: number }>;
  "odr-pages-change": CustomEvent<null>;
  "odr-pagination-change": CustomEvent<PaginationState>;
  "odr-pagination-leave": CustomEvent<null>;
  "odr-search-state": CustomEvent<{ active: boolean }>;
  /// On the element of the sheet: a move of the pin past what the page renders.
  "odr-sheet-move-refused": CustomEvent<CellPosition>;
  "odr-sheet-select": CustomEvent<null>;
}

/// What WebKit sends for the pinch of a trackpad.
export interface PinchEvent extends MouseEvent {
  scale: number;
}

interface PinchEvents {
  gesturestart: PinchEvent;
  gesturechange: PinchEvent;
}

declare global {
  interface DocumentEventMap extends PageEvents {}
  interface HTMLElementEventMap extends PageEvents, PinchEvents {}

  interface Window {
    /// Every bundle carries `lifecycle.ts`; the first one's is the page's.
    odrFrontend?: Frontend;
  }
}

interface Frontend {
  registry: Registry;
  /// The document of a page core wrote, null where `autoStart` is off.
  home: Context | null;
  /// Whose chunk a script on its way fills.
  scripts: WeakMap<Element, Context>;
}

export const odr = (window.odr ??= {} as OdrPage) as unknown as Page;

/// The api of a document the host creates: the callbacks it gave.
function apiWith(callbacks?: OdrCallbacks | null): Page {
  Object.keys(callbacks ?? {}).forEach((name) => {
    if (!/^on[A-Z]/.test(name)) {
      throw new TypeError(`no such callback: ${name}`);
    }
  });
  return { ...callbacks } as unknown as Page;
}

function open(): Frontend {
  const registry = new Registry();
  const opened: Frontend = { registry, home: null, scripts: new WeakMap() };
  odr.create = (root, callbacks) => {
    if (!(root instanceof HTMLElement)) {
      throw new TypeError("the root is no element");
    }
    return registry.create(root, apiWith(callbacks)).api;
  };
  // A chunk script knows `window.odr` alone. One that comes after its document
  // was destroyed fills nothing.
  const waiting = () => {
    const script = document.currentScript;
    const context = (script && opened.scripts.get(script)) ?? opened.home;
    return context === null || context.ended
      ? undefined
      : context.parts.chunkScripts;
  };
  odr.chunks = {
    fill(index: number | string, html: string) {
      const scripts = waiting();
      if (scripts !== undefined) {
        scripts.fill(index, html);
      }
    },
    text(byKey: Record<string, string>) {
      const scripts = waiting();
      if (scripts !== undefined) {
        scripts.text(byKey);
      }
    },
  } as Page["chunks"];
  if (odr.autoStart !== false) {
    opened.home = registry.create(document.body, odr);
  }
  return opened;
}
const frontend = (window.odrFrontend ??= open());

export function define(feature: Feature) {
  frontend.registry.define(feature);
}

/// Says that @p script fills chunks of @p context.
export function claim(script: Element, context: Context) {
  frontend.scripts.set(script, context);
}
