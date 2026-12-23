import type {
  Annotation,
  AnnotationColor,
  AnnotationOptions,
  AnnotationStyle,
  AnnotationTool,
  BlankPage,
  InkAnnotation,
  KeptPage,
  MarkupAnnotation,
  MarkupType,
} from "../page-api";
import { odr } from "./odr.ts";

type Point = [x: number, y: number];
type Size = [width: number, height: number];
/// In page-box points.
type Box = [left: number, top: number, right: number, bottom: number];

/// In client coordinates.
interface ClientBox {
  left: number;
  top: number;
  right: number;
  bottom: number;
}

/// What tells a mark of the file: `saved` is its object, and `id` is made of
/// that and the page.
interface Saved {
  id: string;
  saved: string;
}

interface NotSaved {
  saved?: undefined;
}

type PendingInk = InkAnnotation & NotSaved;
type PendingMark = PendingInk | (MarkupAnnotation & NotSaved);
type SavedInk = Omit<InkAnnotation, "id"> & Saved;
type SavedMark =
  | SavedInk
  | (Pick<MarkupAnnotation, "page" | "boxes"> & Saved & { type: "markup" });

/// Takes a mark off the file.
interface Erasure {
  id: number;
  type: "erase";
  page: number;
  saved: string;
}

type PageChange =
  | { op: "remove"; index: number }
  | { op: "move"; index: number; to: number }
  | { op: "rotate"; index: number; degrees: number }
  | { op: "insert"; index: number };
type PageOp = PageChange & { id: number; type: "page" };

type Entry = PendingMark | Erasure | PageOp;

/// A page of the arrangement: one of the source, or a blank one, by the id of
/// the op that added it.
type Slot =
  | { page: number; blank?: undefined; rotate: number }
  | { blank: number; page?: undefined; rotate: number };

interface SourcePage {
  page: number;
  element: HTMLElement;
}

interface StampShape {
  strokes: number[][];
  width: number;
  height: number;
}

interface Gesture {
  page: HTMLElement;
  pointer: number;
}

interface Placing extends Gesture {
  annotation: PendingInk;
  from: Point;
}

interface Erasing extends Gesture {
  at: Point;
  saved: SavedMark[];
  erased: boolean;
}

interface Adjusting extends Gesture {
  mark: PendingInk | SavedInk;
  strokes: number[][] | null;
  corner: string | null;
  from: Point;
}

/// What `PdfFile::annotate` reads.
interface Payload {
  version: number;
  annotations: object[];
  pages?: (KeptPage | BlankPage)[];
}

const SVG = "http://www.w3.org/2000/svg";

let tool: AnnotationTool | null = null;
let color: AnnotationColor = [1, 0.9, 0.2];
let width = 2;
// never changed in place, since `past` and `undone` hold earlier ones
let pending: Entry[] = [];
// what `pending` was before each change, newest last
let past: Entry[][] = [];
// what `undo` took, newest last; any other change drops it
let undone: Entry[][] = [];
let nextId = 1;
// what `setStamp` holds: strokes moved to the origin, and their extent
let stamp: StampShape | null = null;
// the id of the placed stamp that shows its handles, null for none
let selected: number | string | null = null;

function copyArrays<T>(value: T): T {
  return Array.isArray(value) ? (value.map(copyArrays) as T) : value;
}

function snapshot<T extends object>(value: T): T {
  const copy = {} as T;
  (Object.keys(value) as (keyof T)[]).forEach((key) => {
    copy[key] = copyArrays(value[key]);
  });
  return copy;
}

/// Gesture policy, the viewer's to set. `inkPointerTypes` null takes any.
const options: AnnotationOptions = {
  markOnSelection:
    document.body.getAttribute("data-odr-annotation-mark-on-selection") ===
    "true",
  inkPointerTypes: null,
  touchAction: "none",
  overscrollBehavior: "contain",
  /// How wide the eraser reaches, in points.
  eraserWidth: 12,
  /// The width in points a stamp takes where a tap places it.
  stampWidth: 144,
};

/// Raised as what is pending changes, as `{count, canUndo, canRedo}`; a
/// gesture counts once it ends.
odr.onAnnotationChange = function () {};
// `{reason, page}`: `lastPage` where `removePage` would leave no page of the
// document's own, `partialDocument` where a page call would arrange a document
// of which the view shows only some pages.
odr.onAnnotationRefused = function (event) {
  console.warn(`annotation refused: ${event.reason}`);
};

/// Raised as another tool is armed, or none: `{tool}`, as `getTool` answers.
odr.onAnnotationToolChange = function () {};

let reported = pending;

function changed() {
  if (pending === reported) {
    return;
  }
  reported = pending;
  if (typeof odr.onAnnotationChange === "function") {
    odr.onAnnotationChange({
      count: pending.length,
      canUndo: past.length > 0,
      canRedo: undone.length > 0,
    });
  }
}

/// Makes @p next what is pending, as one step of the history.
function commit(next: Entry[]) {
  past.push(pending);
  pending = next;
  undone = [];
}

function add(annotation: Entry) {
  commit(pending.concat([annotation]));
}

/// Steps through the history, but not under a gesture that is adding to it.
function step(from: Entry[][], to: Entry[][]) {
  if (from.length === 0 || livePointer() !== null) {
    return;
  }
  to.push(pending);
  pending = from.pop()!;
  redraw();
  changed();
}

function pages(): HTMLElement[] {
  return Array.from(document.querySelectorAll<HTMLElement>("[data-odr-space]"));
}

function pageOf(index: number): HTMLElement | null {
  const all = pages();
  for (let i = 0; i < all.length; ++i) {
    if (+all[i].getAttribute("data-odr-page")! === index) {
      return all[i];
    }
  }
  return null;
}

/// The layout size of @p element, read off its style where `single` hides
/// it.
function sizeOf(element: HTMLElement): Size {
  if (element.offsetWidth > 0) {
    return [element.offsetWidth, element.offsetHeight];
  }
  const style = getComputedStyle(element);
  return [parseFloat(style.width) || 0, parseFloat(style.height) || 0];
}

/// The size of a page's content before any turn.
function frameSize(page: HTMLElement): Size {
  const frame = frameOf(page);
  if (turnOf(page) !== 0 && frame !== page) {
    return sizeOf(frame);
  }
  const size = sizeOf(page);
  // one that has not loaded has only its box, whose sides a turn swaps
  return turnOf(page) % 2 === 1 ? (size.reverse() as Size) : size;
}

/// Any page that shows, for `layoutScale`.
function shownPage(): HTMLElement | undefined {
  return pages().filter((page) => page.offsetWidth > 0)[0];
}

/// What an event's point is scaled by to reach the space the rects report,
/// which is the space `toBox` takes. A webkit view leaves the fit's zoom out
/// of a rect while an event carries it; a chromium one reports both alike.
/// Read once per event, not per sample: each call costs two layouts.
function layoutScale(page: HTMLElement | undefined): number {
  if (!page || !odr.getViewportRect) {
    return 1;
  }
  const drawn = odr.getViewportRect(page);
  const raw = page.getBoundingClientRect();
  return drawn && drawn.width && raw.width ? raw.width / drawn.width : 1;
}

/// What a page's content and overlays sit in, which `rotatePage` turns.
function frameOf(page: HTMLElement): HTMLElement {
  return page.querySelector<HTMLElement>(":scope > .pc") || page;
}

/// Quarter turns clockwise `rotatePage` gave the page.
function turnOf(page: HTMLElement): number {
  return Number(page.getAttribute("data-odr-turn")) || 0;
}

/// A layout point to page-box points of the page as shown. The page box is
/// laid out in inches, so its own layout width in css pixels gives the
/// scale a zoom transform is applied on top of.
function toShown(page: HTMLElement, x: number, y: number): Point {
  const rect = page.getBoundingClientRect();
  const zoom = page.offsetWidth ? rect.width / page.offsetWidth : 1;
  return [((x - rect.left) / zoom) * 0.75, ((y - rect.top) / zoom) * 0.75];
}

/// Page-box points of the page as shown to those of the page as rendered
/// (y-down, the unit the overlay draws in), undoing a turn made here.
function unturn(page: HTMLElement, p: Point): Point {
  const size = frameSize(page);
  const w = size[0] * 0.75;
  const h = size[1] * 0.75;
  const turned: Point[] = [
    [p[0], p[1]],
    [p[1], h - p[0]],
    [w - p[0], h - p[1]],
    [w - p[1], p[0]],
  ];
  return turned[turnOf(page)];
}

function toBox(page: HTMLElement, x: number, y: number): Point {
  return unturn(page, toShown(page, x, y));
}

/// Page-box points to pdf user space, through the page's own inverse.
function toUserSpace(page: HTMLElement, x: number, y: number): Point {
  const m = page.getAttribute("data-odr-space")!.split(",").map(Number);
  return [m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]];
}

/// Two overlays per page: `multiply` for the washes that have to let the
/// text through, and a normal one for the marks drawn on top of it.
function overlay(page: HTMLElement, multiply: boolean): SVGSVGElement {
  const name = multiply ? "an an-m" : "an";
  const frame = frameOf(page);
  let svg = frame.querySelector<SVGSVGElement>(`:scope > svg[class="${name}"]`);
  if (!svg) {
    svg = document.createElementNS(SVG, "svg");
    svg.setAttribute("class", name);
    svg.setAttribute("preserveAspectRatio", "none");
    frame.appendChild(svg);
  }
  const size = frameSize(page);
  svg.setAttribute("viewBox", `0 0 ${size[0] * 0.75} ${size[1] * 0.75}`);
  // no content turns it before the page has loaded
  if (frame === page) {
    turnBox(svg, turnOf(page), `${size[0]}px`, `${size[1]}px`);
  }
  return svg;
}

/// Turns @p element, @p width by @p height, about the corner of its page.
function turnBox(
  element: HTMLElement | SVGElement,
  q: number,
  width: string,
  height: string,
) {
  const style = element.style;
  style.width = q === 0 ? "" : width;
  style.height = q === 0 ? "" : height;
  style.transformOrigin = q === 0 ? "" : "0 0";
  style.transform = turnTransform(q, width, height);
}

function turnTransform(q: number, width: string, height: string): string {
  return [
    "",
    `translateX(${height}) rotate(90deg)`,
    `translate(${width}, ${height}) rotate(180deg)`,
    `translateY(${width}) rotate(270deg)`,
  ][q];
}

function css(c: AnnotationColor): string {
  return `rgb(${c
    .map((v) => Math.round(Math.max(0, Math.min(1, v)) * 255))
    .join(",")})`;
}

function inkPath(strokes: number[][]): string {
  return strokes
    .map((s) => {
      let d = `M ${s[0]} ${s[1]}`;
      for (let i = 2; i < s.length; i += 2) {
        d += ` L ${s[i]} ${s[i + 1]}`;
      }
      return d;
    })
    .join(" ");
}

/// `[left, top, right, bottom]` of @p strokes. A signature runs to many
/// thousand points, too many to spread.
function extentOf(strokes: number[][]): Box {
  const box: Box = [Infinity, Infinity, -Infinity, -Infinity];
  strokes.forEach((s) => {
    for (let i = 0; i < s.length; i += 2) {
      box[0] = Math.min(box[0], s[i]);
      box[1] = Math.min(box[1], s[i + 1]);
      box[2] = Math.max(box[2], s[i]);
      box[3] = Math.max(box[3], s[i + 1]);
    }
  });
  return box;
}

function draw(annotation: PendingMark | SavedInk): SVGPathElement | null {
  const page = pageOf(annotation.page);
  if (!page) {
    return null;
  }
  const svg = overlay(page, annotation.type === "highlight");
  const node = document.createElementNS(SVG, "path");
  if (annotation.type === "ink") {
    node.setAttribute("d", inkPath(annotation.strokes));
    node.setAttribute("fill", "none");
    node.setAttribute("stroke", css(annotation.color));
    node.setAttribute("stroke-width", String(annotation.width));
    node.setAttribute("stroke-linecap", "round");
    node.setAttribute("stroke-linejoin", "round");
  } else {
    node.setAttribute(
      "d",
      annotation.boxes.map(barPath(annotation.type)).join(" "),
    );
    if (annotation.type === "squiggly") {
      node.setAttribute("fill", "none");
      node.setAttribute("stroke", css(annotation.color));
      node.setAttribute("stroke-width", "1");
    } else {
      node.setAttribute("fill", css(annotation.color));
    }
  }
  node.setAttribute("data-odr-annotation", String(annotation.id));
  svg.appendChild(node);
  return node;
}

/// The shape one covered box gets, in page-box points.
function barPath(type: MarkupType): (box: Box) => string {
  return function (b) {
    const h = b[3] - b[1];
    if (type === "highlight") {
      return rect(b[0], b[1], b[2] - b[0], h);
    }
    // `b[3]` is the bottom of the glyph boxes, so an underline and a
    // squiggle hang below it. A strike-out is the one meant to cross.
    if (type === "underline") {
      return rect(b[0], b[3], b[2] - b[0], Math.max(h / 16, 0.5));
    }
    if (type === "strikeOut") {
      return rect(b[0], b[1] + h / 2, b[2] - b[0], Math.max(h / 16, 0.5));
    }
    const step = Math.max(h / 8, 1);
    let d = `M ${b[0]} ${b[3]}`;
    let up = true;
    for (let x = b[0] + step; x < b[2]; x += step, up = !up) {
      d += ` L ${x} ${up ? b[3] + step : b[3]}`;
    }
    return d;
  };
}

function rect(x: number, y: number, w: number, h: number): string {
  return `M ${x} ${y} h ${w} v ${h} h ${-w} Z`;
}

/// The marks the file has on @p page that no pending entry erases, each as a
/// pending one with `saved`, its object.
function savedMarks(page: HTMLElement): SavedMark[] {
  const index = +page.getAttribute("data-odr-page")!;
  return Array.from(page.querySelectorAll("[data-odr-mark]"), (node) => {
    const mark: SavedMark = JSON.parse(node.getAttribute("data-odr-mark")!);
    mark.page = index;
    mark.saved = node.getAttribute("data-odr-saved")!;
    mark.id = `${index}:${mark.saved}`;
    return mark;
  }).filter((mark) => !isErased(mark.page, mark.saved));
}

function isErased(page: number, saved: string): boolean {
  return pending.some(
    (a) => a.type === "erase" && a.page === page && a.saved === saved,
  );
}

/// The entry of `pending` that takes a saved @p mark off the file.
function erasure(mark: SavedMark): Erasure {
  return {
    id: nextId++,
    type: "erase",
    page: mark.page,
    saved: mark.saved,
  };
}

function showSaved() {
  // a page that cannot be placed on has no index
  const nodes = document.querySelectorAll<HTMLElement | SVGElement>(
    "[data-odr-page] [data-odr-mark]",
  );
  nodes.forEach((node) => {
    const page = node.closest("[data-odr-page]")!;
    const gone = isErased(
      +page.getAttribute("data-odr-page")!,
      node.getAttribute("data-odr-saved")!,
    );
    node.style.display = gone ? "none" : "";
  });
}

/// Hides the file's own drawing of @p mark for one that can follow a drag.
function drawInPlace(mark: SavedInk): SVGPathElement | null {
  adjusting!.page.querySelector<HTMLElement | SVGElement>(
    `[data-odr-saved="${mark.saved}"]`,
  )!.style.display = "none";
  return draw(mark);
}

function redraw() {
  layOut();
  showSaved();
  pages().forEach((page) => {
    frameOf(page)
      .querySelectorAll(":scope > svg.an")
      .forEach((svg) => {
        svg.textContent = "";
      });
  });
  pending.filter(isMark).forEach(draw);
  if (placing) {
    draw(placing.annotation);
  }
  if (adjusting && adjusting.strokes !== null && adjusting.mark.saved) {
    drawInPlace(adjusting.mark);
  }
  // a rebuild throws away the node a live stroke draws into
  const live =
    stroke || (placing && placing.annotation) || (adjusting && adjusting.mark);
  strokeNode = live ? nodeOf(live) : null;
  drawHandles();
}

function nodeOf(annotation: { id: number | string }): SVGPathElement | null {
  return document.querySelector<SVGPathElement>(
    `[data-odr-annotation="${annotation.id}"]`,
  );
}

function pushBox(
  byPage: Record<string, Box[]>,
  left: number,
  top: number,
  right: number,
  bottom: number,
) {
  if (right - left < 0.5 || bottom - top < 0.5) {
    return;
  }
  const page = pageAt((left + right) / 2, (top + bottom) / 2);
  if (!page) {
    return;
  }
  const index = +page.getAttribute("data-odr-page")!;
  const a = toBox(page, left, top);
  const b = toBox(page, right, bottom);
  // a turned page swaps the corners
  (byPage[index] = byPage[index] || []).push([
    Math.min(a[0], b[0]),
    Math.min(a[1], b[1]),
    Math.max(a[0], b[0]),
    Math.max(a[1], b[1]),
  ]);
}

/// The selection-layer nodes a range touches. The gap spacers count: a word
/// break is inside what the reader marked, and leaving it out breaks one
/// mark into a bar per word.
const RUNS = ".sr,.sg,.sw";

function selectedRuns(selection: Selection, range: Range): Element[] {
  let scope = range.commonAncestorContainer as Element | null;
  if (!scope!.querySelectorAll) {
    scope = scope!.parentElement;
  }
  if (!scope) {
    return [];
  }
  const self = scope.closest ? scope.closest(RUNS) : null;
  if (self) {
    return [self];
  }
  return Array.from(scope.querySelectorAll(RUNS)).filter((run) =>
    selection.containsNode(run, true),
  );
}

/// Every glyph-layer rect on the page, read once per mark. `runBox` walks
/// this rather than the DOM, which would be a layout per run.
function glyphRects(): DOMRect[] {
  const out: DOMRect[] = [];
  const glyphs = document.querySelectorAll(".g");
  for (let i = 0; i < glyphs.length; ++i) {
    if (glyphs[i].textContent.length === 0) {
      continue;
    }
    const r = glyphs[i].getBoundingClientRect();
    if (r.width >= 0.2 && r.height >= 0.2) {
      out.push(r);
    }
  }
  return out;
}

/// @p box grown to the glyphs it stands over. The selection layer states one
/// em of a substituted font, and a descender falls out of it, so a mark that
/// takes that box alone cuts the tails off the text it marks.
function overInk(
  box: ClientBox,
  glyphs: ClientBox[],
): [top: number, bottom: number] {
  let top = box.top;
  let bottom = box.bottom;
  const reach = (box.bottom - box.top) / 2;
  for (let i = 0; i < glyphs.length; ++i) {
    const g = glyphs[i];
    if (g.right <= box.left || g.left >= box.right) {
      continue;
    }
    const middle = (g.top + g.bottom) / 2;
    if (middle < box.top - reach || middle > box.bottom + reach) {
      continue;
    }
    top = Math.min(top, g.top);
    bottom = Math.max(bottom, g.bottom);
  }
  return [top, bottom];
}

/// Whether two client boxes touch on one line: lines set tight overlap a
/// little too.
function touch(a: ClientBox, b: ClientBox): boolean {
  const shared = Math.min(a.bottom, b.bottom) - Math.max(a.top, b.top);
  return (
    a.left - b.right < 0.6 &&
    b.left - a.right < 0.6 &&
    shared > Math.min(a.bottom - a.top, b.bottom - b.top) / 2
  );
}

/// Client boxes of one line that touch become one: a pdf quad is per line,
/// and two of them meeting leaves a seam in the paint.
function joined(boxes: ClientBox[]): ClientBox[] {
  const out: ClientBox[] = [];
  boxes
    .slice()
    .sort((a, b) => a.top - b.top || a.left - b.left)
    .forEach((b) => {
      const line = {
        left: b.left,
        top: b.top,
        right: b.right,
        bottom: b.bottom,
      };
      for (let i = out.length - 1; i >= 0; --i) {
        if (touch(line, out[i])) {
          const met = out.splice(i, 1)[0];
          line.left = Math.min(line.left, met.left);
          line.right = Math.max(line.right, met.right);
          line.top = Math.min(line.top, met.top);
          line.bottom = Math.max(line.bottom, met.bottom);
          // it may reach one passed over
          i = out.length;
        }
      }
      out.push(line);
    });
  return out;
}

/// One run's covered box; a partly selected run takes its horizontal edges
/// from the rects, clamped to the run, and its vertical ones from the ink.
function runBox(
  run: Element,
  rects: DOMRectList,
  selection: Selection,
  glyphs: ClientBox[],
): ClientBox | null {
  const box = run.getBoundingClientRect();
  let left = box.left;
  let right = box.right;
  if (!selection.containsNode(run, false)) {
    left = Infinity;
    right = -Infinity;
    for (let i = 0; i < rects.length; ++i) {
      const rect = rects[i];
      if (
        rect.width < 0.5 ||
        rect.bottom <= box.top ||
        rect.top >= box.bottom ||
        rect.right <= box.left ||
        rect.left >= box.right
      ) {
        continue;
      }
      left = Math.min(left, Math.max(rect.left, box.left));
      right = Math.max(right, Math.min(rect.right, box.right));
    }
  }
  if (right - left < 0.5) {
    return null;
  }
  const ink = overInk(box, glyphs);
  return { left, top: ink[0], right, bottom: ink[1] };
}

/// The boxes a selection covers, per page, in page-box points. Horizontally
/// the run's box, not the range's rect: that rect follows whatever font the
/// browser substituted for the layer.
function selectionBoxes(): Record<string, Box[]> {
  const selection = window.getSelection();
  const byPage: Record<string, Box[]> = {};
  if (!selection || selection.isCollapsed) {
    return byPage;
  }
  const glyphs = glyphRects();
  const boxes: ClientBox[] = [];
  for (let r = 0; r < selection.rangeCount; ++r) {
    const range = selection.getRangeAt(r);
    const rects = range.getClientRects();
    const runs = selectedRuns(selection, range);
    for (let i = 0; i < runs.length; ++i) {
      const box = runBox(runs[i], rects, selection, glyphs);
      if (box !== null) {
        boxes.push(box);
      }
    }
    if (runs.length === 0) {
      // no selection layer under it
      for (let k = 0; k < rects.length; ++k) {
        boxes.push(rects[k]);
      }
    }
  }
  joined(boxes).forEach((b) => {
    pushBox(byPage, b.left, b.top, b.right, b.bottom);
  });
  return byPage;
}

function pageAt(x: number, y: number): HTMLElement | null {
  const all = pages();
  for (let i = 0; i < all.length; ++i) {
    const rect = all[i].getBoundingClientRect();
    if (
      x >= rect.left &&
      x <= rect.right &&
      y >= rect.top &&
      y <= rect.bottom
    ) {
      return all[i];
    }
  }
  return null;
}

/// One annotation per page the selection covers. `keep` holds the selection,
/// which the automatic path cannot: the next `selectionchange` re-marks it.
function markSelection(
  type: AnnotationTool | null,
  rgb: AnnotationColor,
  keep: boolean,
): boolean {
  if (!type || takesPointer(type)) {
    return false;
  }
  const byPage = selectionBoxes();
  let added = false;
  Object.keys(byPage).forEach((index) => {
    add({
      id: nextId++,
      page: +index,
      type,
      boxes: byPage[index],
      color: rgb.slice() as AnnotationColor,
    });
    added = true;
  });
  if (added) {
    if (!keep) {
      window.getSelection()!.removeAllRanges();
    }
    redraw();
    changed();
  }
  return added;
}

/// Whether @p type works under the pointer rather than on a selection.
function takesPointer(
  type: AnnotationTool | null,
): type is Exclude<AnnotationTool, MarkupType> {
  return type === "ink" || type === "stamp" || type === "eraser";
}

const MARKS: AnnotationTool[] = [
  "highlight",
  "underline",
  "strikeOut",
  "squiggly",
];

function known(type: AnnotationTool | null) {
  if (type && MARKS.indexOf(type) === -1 && !takesPointer(type)) {
    throw new Error(`odr.annotation: unknown tool ${type}`);
  }
}

function arm(value: AnnotationTool | null) {
  known(value);
  if (value === "stamp" && !stamp) {
    throw new Error("odr.annotation: no stamp is set");
  }
  const before = tool;
  tool = value || null;
  if (tool !== null) {
    select(null);
  }
  const drawing = takesPointer(tool);
  pages().forEach((page) => {
    page.classList.toggle("an-draw", drawing);
  });
  document.documentElement.classList.toggle("an-drawing", drawing);
  if (tool !== before && typeof odr.onAnnotationToolChange === "function") {
    odr.onAnnotationToolChange({ tool });
  }
}

function rgbOf(value: AnnotationColor): AnnotationColor {
  const rgb = value.slice(0, 3).map(Number);
  if (rgb.length < 3 || !rgb.every(isFinite)) {
    throw new Error("odr.annotation: a color is three numbers");
  }
  return rgb as AnnotationColor;
}

function widthOf(value: number): number {
  const points = Number(value);
  if (value === null || !isFinite(points) || points < 0) {
    throw new Error("odr.annotation: a width is a number of points");
  }
  return points;
}

function applyStyle(style?: AnnotationStyle | null) {
  if (style && style.color) {
    color = rgbOf(style.color);
  }
  if (style && style.width !== undefined) {
    width = widthOf(style.width);
  }
}

/// Marks the selection once and disarms, if there is anything to mark.
function markOnce(
  type: AnnotationTool | null,
  style?: AnnotationStyle | null,
): boolean {
  known(type);
  const rgb = style && style.color ? rgbOf(style.color) : color;
  if (!markSelection(type, rgb, false)) {
    return false;
  }
  arm(null);
  return true;
}

let stroke: PendingInk | null = null;
let strokeNode: SVGPathElement | null = null;
let strokePointer: number | null = null;
let strokeData = "";
let strokeFrame = 0;
let pointerDown = false;
let settle = 0;
// a stamp being placed: `{annotation, page, from, pointer}`; it is pending
// once the gesture ends
let placing: Placing | null = null;

// the eraser going over a page: `{page, pointer, at, saved, erased}`,
// `saved` the file's marks it has not taken
let erasing: Erasing | null = null;

// the selected stamp under a drag: `{mark, strokes, page, pointer, corner,
// from}`, `strokes` where the drag has them, null before it moves
let adjusting: Adjusting | null = null;
// where a pointer went down with no tool armed: `{pointer, x, y}`
let tap: { pointer: number; x: number; y: number } | null = null;

function livePointer(): number | null {
  const gesture = placing || erasing || adjusting;
  return stroke ? strokePointer : gesture ? gesture.pointer : null;
}

/// One dom write per frame; a pen reports faster than the page paints.
function flushStroke() {
  strokeFrame = 0;
  if (strokeNode) {
    strokeNode.setAttribute("d", strokeData);
  }
}

function scheduleFlush() {
  if (!strokeFrame) {
    strokeFrame = window.requestAnimationFrame(flushStroke);
  }
}

/// A drag fires `selectionchange` on every character it covers, so the mark
/// waits for the gesture that makes it to end rather than taking the first
/// character and tearing the selection out from under the pointer.
function scheduleMark() {
  if (!options.markOnSelection || !tool || takesPointer(tool) || pointerDown) {
    return;
  }
  window.clearTimeout(settle);
  settle = window.setTimeout(() => {
    markSelection(tool, color, false);
  }, 50);
}

/// A link would take a dragged selection's end to the page's end.
let dragging = false;
let handles = false;

function updateSelecting() {
  const selection = window.getSelection();
  document.documentElement.classList.toggle(
    "odr-selecting",
    dragging || (handles && selection !== null && !selection.isCollapsed),
  );
}

function inkTakes(event: PointerEvent): boolean {
  return (
    options.inkPointerTypes === null ||
    options.inkPointerTypes.indexOf(event.pointerType) !== -1
  );
}

function onPointerDown(event: PointerEvent) {
  // another pointer cannot take over a stroke; the same one going down again
  // lost its pointerup and starts afresh
  if (livePointer() !== null && event.pointerId !== livePointer()) {
    return;
  }
  if (event.button === 0 && startAdjusting(event)) {
    return;
  }
  tap =
    tool === null && event.button === 0
      ? { pointer: event.pointerId, x: event.clientX, y: event.clientY }
      : null;
  pointerDown = true;
  // a new gesture supersedes a mark the previous one had queued
  window.clearTimeout(settle);
  const target = event.target as Element;
  dragging = !(target.closest && target.closest(".lk"));
  // handles move without pointer events
  handles = event.pointerType !== "mouse";
  updateSelecting();
  if (tool === "stamp" && event.button === 0) {
    startStamp(event);
    return;
  }
  if (
    (tool !== "ink" && tool !== "eraser") ||
    event.button !== 0 ||
    !inkTakes(event)
  ) {
    return;
  }
  const scale = layoutScale(shownPage());
  const x = event.clientX * scale;
  const y = event.clientY * scale;
  const page = pageAt(x, y);
  if (!page) {
    return;
  }
  event.preventDefault();
  const p = toBox(page, x, y);
  if (tool === "eraser") {
    erasing = {
      page,
      pointer: event.pointerId,
      at: p,
      saved: savedMarks(page),
      erased: false,
    };
    eraseTo(p);
    page.setPointerCapture(event.pointerId);
    return;
  }
  stroke = {
    id: nextId++,
    page: +page.getAttribute("data-odr-page")!,
    type: "ink",
    strokes: [[p[0], p[1]]],
    color: color.slice() as AnnotationColor,
    width,
  };
  add(stroke);
  strokePointer = event.pointerId;
  strokeData = `M ${p[0]} ${p[1]}`;
  strokeNode = draw(stroke);
  page.setPointerCapture(event.pointerId);
}

function onPointerMove(event: PointerEvent) {
  if (placing && event.pointerId === placing.pointer) {
    moveStamp(event);
    return;
  }
  if (adjusting && event.pointerId === adjusting.pointer) {
    adjust(event);
    return;
  }
  if (erasing && event.pointerId === erasing.pointer) {
    const scaled = layoutScale(erasing.page);
    eraseTo(
      toBox(erasing.page, event.clientX * scaled, event.clientY * scaled),
    );
    return;
  }
  if (!stroke || event.pointerId !== strokePointer) {
    return;
  }
  const page = pageOf(stroke.page)!;
  const points = stroke.strokes[0];
  // a synthetic event coalesces none, and is its own sample
  let samples =
    typeof event.getCoalescedEvents === "function"
      ? event.getCoalescedEvents()
      : [];
  if (samples.length === 0) {
    samples = [event];
  }
  let appended = false;
  const scale = layoutScale(page);
  for (let i = 0; i < samples.length; ++i) {
    const p = toBox(
      page,
      samples[i].clientX * scale,
      samples[i].clientY * scale,
    );
    // drop the sub-point jitter a pointer emits while nearly still
    if (
      Math.abs(p[0] - points[points.length - 2]) +
        Math.abs(p[1] - points[points.length - 1]) <
      0.5
    ) {
      continue;
    }
    points.push(p[0], p[1]);
    strokeData += ` L ${p[0]} ${p[1]}`;
    appended = true;
  }
  if (appended) {
    scheduleFlush();
  }
}

function onPointerUp(event: PointerEvent) {
  if (livePointer() !== null && event.pointerId !== livePointer()) {
    return;
  }
  if (adjusting) {
    endAdjusting(event);
    return;
  }
  if (tap && event.type === "pointerup" && event.pointerId === tap.pointer) {
    selectAt(event);
  }
  pointerDown = false;
  dragging = false;
  updateSelecting();
  scheduleMark();
  if (placing) {
    endStamp(event);
    return;
  }
  if (erasing) {
    if (event.type === "pointerup") {
      onPointerMove(event);
    }
    erasing = null;
    changed();
    return;
  }
  if (!stroke) {
    return;
  }
  if (event.type === "pointerup") {
    onPointerMove(event);
  }
  const points = stroke.strokes[0];
  if (points.length < 4) {
    // a tap with no drag leaves a dot, which is a legitimate mark
    points.push(points[0], points[1]);
    strokeData += ` L ${points[0]} ${points[1]}`;
  }
  flushStroke();
  stroke = null;
  strokeNode = null;
  strokePointer = null;
  changed();
}

/// How far @p p is from the segment @p a to @p b.
function pointDistance(p: Point, a: Point, b: Point): number {
  const dx = b[0] - a[0];
  const dy = b[1] - a[1];
  const length = dx * dx + dy * dy;
  let t = length ? ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / length : 0;
  t = Math.max(0, Math.min(1, t));
  return Math.hypot(a[0] + t * dx - p[0], a[1] + t * dy - p[1]);
}

/// Which side of the line @p a to @p b the point @p p is on, by its sign.
function side(a: Point, b: Point, p: Point): number {
  return (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0]);
}

function segmentDistance(a: Point, b: Point, c: Point, d: Point): number {
  if (side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0) {
    return 0;
  }
  return Math.min(
    pointDistance(a, c, d),
    pointDistance(b, c, d),
    pointDistance(c, a, b),
    pointDistance(d, a, b),
  );
}

/// Whether the eraser touches @p mark on its way from @p a to @p b.
function touches(mark: PendingMark | SavedMark, a: Point, b: Point): boolean {
  let reach = options.eraserWidth / 2;
  if (mark.type === "ink") {
    reach += mark.width / 2;
    return mark.strokes.some((s) => {
      for (let i = 0; i < s.length; i += 2) {
        // a stroke of one point is a dot
        const j = Math.min(i + 2, s.length - 2);
        if (
          segmentDistance(a, b, [s[i], s[i + 1]], [s[j], s[j + 1]]) <= reach
        ) {
          return true;
        }
      }
      return false;
    });
  }
  return mark.boxes.some((box) => {
    const corners: Point[] = [
      [box[0], box[1]],
      [box[2], box[1]],
      [box[2], box[3]],
      [box[0], box[3]],
    ];
    return (
      (a[0] >= box[0] && a[0] <= box[2] && a[1] >= box[1] && a[1] <= box[3]) ||
      corners.some(
        (corner, i) =>
          segmentDistance(a, b, corner, corners[(i + 1) % 4]) <= reach,
      )
    );
  });
}

/// Takes every mark between the eraser's last point and @p to, whole, the
/// file's too; a gesture is one step of the history however many it takes.
function eraseTo(to: Point) {
  const from = erasing!.at;
  const index = +erasing!.page.getAttribute("data-odr-page")!;
  erasing!.at = to;
  let left: Entry[] = pending.filter(
    (a) => !isMark(a) || a.page !== index || !touches(a, from, to),
  );
  const taken = erasing!.saved.filter((a) => touches(a, from, to));
  if (left.length === pending.length && taken.length === 0) {
    return;
  }
  erasing!.saved = erasing!.saved.filter((a) => taken.indexOf(a) === -1);
  left = left.concat(taken.map(erasure));
  if (erasing!.erased) {
    pending = left;
  } else {
    commit(left);
    erasing!.erased = true;
  }
  redraw();
}

/// The stamp's strokes in page-box points, upright on the page as shown: a
/// tap's box centres it on the point at `stampWidth`, a dragged box fits it
/// from the corner the drag started at, and the page holds it whole.
function stampStrokes(page: HTMLElement, from: Point, to: Point): number[][] {
  const pageWidth = page.offsetWidth * 0.75;
  const pageHeight = page.offsetHeight * 0.75;
  const dx = to[0] - from[0];
  const dy = to[1] - from[1];
  const tap = Math.abs(dx) < 4 && Math.abs(dy) < 4;
  // a box with no height to speak of states only a width, and so on
  let scale = tap
    ? Infinity
    : Math.min(
        Math.abs(dx) < 4 ? Infinity : Math.abs(dx) / stamp!.width,
        Math.abs(dy) < 4 ? Infinity : Math.abs(dy) / stamp!.height,
      );
  if (scale === Infinity) {
    scale = options.stampWidth / Math.max(stamp!.width || stamp!.height, 1e-6);
  }
  scale = Math.min(
    scale,
    pageWidth / Math.max(stamp!.width, 1e-6),
    pageHeight / Math.max(stamp!.height, 1e-6),
  );
  const w = stamp!.width * scale;
  const h = stamp!.height * scale;
  let x = tap ? from[0] - w / 2 : dx < 0 ? from[0] - w : from[0];
  let y = tap ? from[1] - h / 2 : dy < 0 ? from[1] - h : from[1];
  x = Math.max(0, Math.min(x, pageWidth - w));
  y = Math.max(0, Math.min(y, pageHeight - h));
  return stamp!.strokes.map((s) => {
    const out: number[] = [];
    for (let i = 0; i < s.length; i += 2) {
      const p = unturn(page, [x + s[i] * scale, y + s[i + 1] * scale]);
      out.push(p[0], p[1]);
    }
    return out;
  });
}

function startStamp(event: PointerEvent) {
  const scale = layoutScale(shownPage());
  const page = pageAt(event.clientX * scale, event.clientY * scale);
  if (!page) {
    return;
  }
  event.preventDefault();
  if (placing) {
    // its pointerup was lost
    add(placing.annotation);
  }
  const from = toShown(page, event.clientX * scale, event.clientY * scale);
  const annotation: PendingInk = {
    id: nextId++,
    page: +page.getAttribute("data-odr-page")!,
    type: "ink",
    stamp: true,
    strokes: stampStrokes(page, from, from),
    color: color.slice() as AnnotationColor,
    width,
  };
  placing = {
    annotation,
    page,
    from,
    pointer: event.pointerId,
  };
  strokeNode = draw(annotation);
  page.setPointerCapture(event.pointerId);
}

function moveStamp(event: PointerEvent) {
  const scale = layoutScale(placing!.page);
  const to = toShown(
    placing!.page,
    event.clientX * scale,
    event.clientY * scale,
  );
  placing!.annotation.strokes = stampStrokes(placing!.page, placing!.from, to);
  strokeData = inkPath(placing!.annotation.strokes);
  scheduleFlush();
}

/// A cancelled gesture places nothing and keeps what redo would bring back;
/// a placed stamp disarms the tool.
function endStamp(event: PointerEvent) {
  const annotation = placing!.annotation;
  if (event.type === "pointerup") {
    moveStamp(event);
    flushStroke();
  }
  placing = null;
  strokeNode = null;
  if (event.type !== "pointerup") {
    redraw();
    return;
  }
  add(annotation);
  // first, since a host may arm another tool as it hears of this one going
  select(annotation.id);
  arm(null);
  changed();
}

// --- the handles of a placed stamp -----------------------------------------

let grips: HTMLElement | null = null;

/// Only a stamp is ever selected.
function selectedMark(): PendingInk | SavedInk | null {
  let marks: (Entry | SavedMark)[] = pending;
  if (typeof selected === "string") {
    const page = pageOf(+selected.split(":")[0]);
    marks = page ? savedMarks(page) : [];
  }
  return (marks.filter((a) => a.id === selected)[0] || null) as
    PendingInk | SavedInk | null;
}

function select(id: number | string | null) {
  selected = id;
  drawHandles();
}

function drawHandles() {
  if (grips) {
    grips.remove();
    grips = null;
  }
  const mark = selectedMark();
  const page = mark && pageOf(mark.page);
  if (!page) {
    return;
  }
  grips = document.createElement("div");
  grips.className = "an-handles";
  ["nw", "ne", "se", "sw"].forEach((corner) => {
    const handle = document.createElement("div");
    handle.setAttribute("data-odr-corner", corner);
    grips!.appendChild(handle);
  });
  placeHandles(page, mark!.strokes);
  frameOf(page).appendChild(grips);
}

function placeHandles(page: HTMLElement, strokes: number[][]) {
  const box = extentOf(strokes);
  grips!.style.left = `${box[0]}pt`;
  grips!.style.top = `${box[1]}pt`;
  grips!.style.width = `${box[2] - box[0]}pt`;
  grips!.style.height = `${box[3] - box[1]}pt`;
  // as the overlay of a page that has not loaded
  if (frameOf(page) === page) {
    const size = frameSize(page);
    grips!.style.transformOrigin = `${-box[0]}pt ${-box[1]}pt`;
    grips!.style.transform = turnTransform(
      turnOf(page),
      `${size[0]}px`,
      `${size[1]}px`,
    );
  }
}

/// Selects the topmost stamp a tap is on, or none.
function selectAt(event: PointerEvent) {
  if (Math.hypot(event.clientX - tap!.x, event.clientY - tap!.y) > 5) {
    return;
  }
  const scale = layoutScale(shownPage());
  const page = pageAt(event.clientX * scale, event.clientY * scale);
  const p = page && toBox(page, event.clientX * scale, event.clientY * scale);
  const marks: (SavedMark | Entry)[] = page
    ? [...savedMarks(page), ...pending]
    : [];
  const hit = marks.filter((a) => {
    if (
      a.type !== "ink" ||
      !a.stamp ||
      a.page !== +page!.getAttribute("data-odr-page")!
    ) {
      return false;
    }
    const box = extentOf(a.strokes);
    // a line has no height of its own to hit
    return (
      p![0] >= box[0] - 6 &&
      p![0] <= box[2] + 6 &&
      p![1] >= box[1] - 6 &&
      p![1] <= box[3] + 6
    );
  });
  select(hit.length > 0 ? hit[hit.length - 1].id : null);
}

/// Takes hold of the selected stamp where @p event is on its grips.
function startAdjusting(event: PointerEvent): boolean {
  if (!grips || !grips.contains(event.target as Node)) {
    return false;
  }
  const mark = selectedMark()!;
  const page = pageOf(mark.page)!;
  const scale = layoutScale(page);
  event.preventDefault();
  adjusting = {
    mark,
    strokes: null,
    page,
    pointer: event.pointerId,
    corner: (event.target as Element).getAttribute("data-odr-corner"),
    from: toBox(page, event.clientX * scale, event.clientY * scale),
  };
  strokeNode = nodeOf(mark);
  page.setPointerCapture(event.pointerId);
  return true;
}

/// Moves the stamp with the pointer, or sizes it from the corner opposite
/// the one held, in proportion. The page holds it whole either way.
function adjust(event: PointerEvent) {
  const scale = layoutScale(adjusting!.page);
  const p = toBox(
    adjusting!.page,
    event.clientX * scale,
    event.clientY * scale,
  );
  const size = frameSize(adjusting!.page).map((length) => length * 0.75);
  const box = extentOf(adjusting!.mark.strokes);
  const by = [p[0] - adjusting!.from[0], p[1] - adjusting!.from[1]];
  if (adjusting!.strokes === null && by[0] === 0 && by[1] === 0) {
    return;
  }
  // each coordinate `v` goes to `origin + (v - origin) * factor + shift`
  let origin = [0, 0];
  let shift = [0, 0];
  let factor = 1;
  if (adjusting!.corner === null) {
    shift = by.map((d, i) =>
      Math.max(-box[i], Math.min(d, size[i] - box[i + 2])),
    );
  } else {
    const right = adjusting!.corner.indexOf("e") !== -1;
    const bottom = adjusting!.corner.indexOf("s") !== -1;
    origin = [right ? box[0] : box[2], bottom ? box[1] : box[3]];
    const side = [
      (right ? box[2] : box[0]) - origin[0],
      (bottom ? box[3] : box[1]) - origin[1],
    ];
    const length = side[0] * side[0] + side[1] * side[1];
    if (length === 0) {
      return;
    }
    factor = 1 + (by[0] * side[0] + by[1] * side[1]) / length;
    factor = Math.max(factor, 12 / Math.sqrt(length));
    side.forEach((d, i) => {
      if (d !== 0) {
        factor = Math.min(
          factor,
          (d > 0 ? size[i] - origin[i] : -origin[i]) / d,
        );
      }
    });
  }
  if (adjusting!.strokes === null && adjusting!.mark.saved) {
    strokeNode = drawInPlace(adjusting!.mark);
  }
  adjusting!.strokes = adjusting!.mark.strokes.map((s) =>
    s.map(
      (v, i) => origin[i % 2] + (v - origin[i % 2]) * factor + shift[i % 2],
    ),
  );
  strokeData = inkPath(adjusting!.strokes);
  scheduleFlush();
  if (grips) {
    placeHandles(adjusting!.page, adjusting!.strokes);
  }
}

/// One drag is one step of the history; a cancelled one is none.
function endAdjusting(event: PointerEvent) {
  if (event.type === "pointerup") {
    adjust(event);
  }
  const mark = adjusting!.mark;
  const strokes = adjusting!.strokes;
  adjusting = null;
  strokeNode = null;
  if (event.type === "pointerup" && strokes !== null) {
    const moved = Object.assign({}, mark, { strokes }) as PendingInk;
    if (mark.saved) {
      delete moved.saved;
      moved.id = nextId++;
      commit(pending.concat([erasure(mark), moved]));
      selected = moved.id;
    } else if (pending.indexOf(mark as PendingInk) !== -1) {
      commit(pending.map((a) => (a === mark ? moved : a)));
    }
  }
  redraw();
  changed();
}

// --- the pages: removed, moved, turned and added ---------------------------

/// What `pending` holds besides marks: `erasure`s, and `{id, type: "page",
/// op, index, to, degrees}`, an op on the arrangement as the ones before it
/// left it.
function isMark(entry: Entry): entry is PendingMark {
  return entry.type !== "erase" && !isPageOp(entry);
}

function isPageOp(entry: Entry): entry is PageOp {
  return entry.type === "page";
}

// the pages as rendered, `[{page, element}]`, read before any is moved
let source: SourcePage[] | null = null;

function sourcePages(): SourcePage[] {
  if (source === null) {
    source = pages().map((element) => ({
      page: +element.getAttribute("data-odr-page")!,
      element,
    }));
  }
  return source;
}

/// `[{page, rotate}]` for a page of the source, `[{blank, rotate}]` for one
/// added here, `blank` the id of the op that added it.
function arrangement(): Slot[] {
  const slots: Slot[] = sourcePages().map((s) => ({ page: s.page, rotate: 0 }));
  pending.forEach((e) => {
    if (e.type !== "page") {
      return;
    }
    if (e.op === "remove") {
      slots.splice(e.index, 1);
    } else if (e.op === "move") {
      slots.splice(e.to, 0, slots.splice(e.index, 1)[0]);
    } else if (e.op === "rotate") {
      slots[e.index].rotate += e.degrees;
    } else {
      slots.splice(e.index, 0, { blank: e.id, rotate: 0 });
    }
  });
  return slots;
}

function quarterTurns(degrees: number): number {
  return (((degrees / 90) % 4) + 4) % 4;
}

// what `shape` states, as a page has it of its own
const SHAPE = ["width", "height", "page", "--odr-pdf-print-height"];
const shapes = new WeakMap<HTMLElement, string[]>();
const sheets: Record<string, HTMLStyleElement> = {};

/// Sizes a page box, and the sheet it prints on, in css pixels.
function shape(page: HTMLElement, width: number, height: number) {
  const name = `odr-shaped-${Math.round(width * 100)}x${Math.round(height * 100)}`;
  if (!sheets[name]) {
    sheets[name] = document.createElement("style");
    sheets[name].textContent = `@page ${name}{size:${width}px ${height}px}`;
    document.head.appendChild(sheets[name]);
  }
  page.style.width = `${width}px`;
  page.style.height = `${height}px`;
  page.style.setProperty("page", name);
  // whole pixels, as core writes it
  page.style.setProperty("--odr-pdf-print-height", `${Math.floor(height)}px`);
}

/// Turns a rendered page's content in its frame, the page box swapping its
/// sides for an odd turn. The content of a page that has not loaded turns
/// once it has.
function turn(page: HTMLElement, degrees: number) {
  const q = quarterTurns(degrees);
  const frame = frameOf(page);
  const framed = frame !== page;
  if (
    q === turnOf(page) &&
    (q === 0 || !framed || frame.style.transform !== "")
  ) {
    return;
  }
  if (!shapes.has(page)) {
    shapes.set(
      page,
      SHAPE.map((name) => page.style.getPropertyValue(name)),
    );
  }
  shapes.get(page)!.forEach((value, i) => {
    page.style.setProperty(SHAPE[i], value);
  });
  if (framed) {
    frame.style.width = frame.style.height = frame.style.transform = "";
  }
  page.removeAttribute("data-odr-turn");
  if (q === 0) {
    return;
  }
  const w = getComputedStyle(page).width;
  const h = getComputedStyle(page).height;
  if (q % 2 === 1) {
    shape(page, parseFloat(h), parseFloat(w));
  }
  page.setAttribute("data-odr-turn", String(q));
  if (!framed) {
    return;
  }
  turnBox(frame, q, w, h);
}

const blanks: Record<string, HTMLElement> = {};
let anchor: Comment | null = null;
let laidOut: string | null = null;

/// The document's pages as `arrangement` has them, once any op has run. A
/// removed page is taken out of the document, so the viewport counts it out.
function layOut() {
  if (anchor === null && !pending.some(isPageOp)) {
    return;
  }
  const all = sourcePages();
  if (all.length === 0) {
    return;
  }
  if (anchor === null) {
    const last = all[all.length - 1].element;
    anchor = document.createComment(" odr-pages ");
    last.parentNode!.insertBefore(anchor, last.nextSibling);
  }
  const parent = anchor.parentNode!;
  const slots = arrangement();
  const byPage: Record<number, HTMLElement> = {};
  all.forEach((s) => {
    byPage[s.page] = s.element;
  });
  slots.forEach((slot) => {
    if (slot.blank === undefined) {
      turn(byPage[slot.page], slot.rotate);
    }
  });
  const key = JSON.stringify(slots);
  if (key === laidOut) {
    return;
  }
  laidOut = key;
  const shown = slots.map((slot) => {
    if (slot.blank === undefined) {
      return byPage[slot.page];
    }
    if (!blanks[slot.blank]) {
      blanks[slot.blank] = document.createElement("div");
      blanks[slot.blank].className = "p odr-page";
      blanks[slot.blank].setAttribute("data-odr-blank", "");
    }
    return blanks[slot.blank];
  });
  let next: ChildNode = anchor;
  for (let i = shown.length - 1; i >= 0; --i) {
    if (shown[i].nextSibling !== next || shown[i].parentNode !== parent) {
      parent.insertBefore(shown[i], next);
    }
    next = shown[i];
  }
  all
    .map((s) => s.element)
    .concat(Object.keys(blanks).map((id) => blanks[id]))
    .forEach((element) => {
      if (element.parentNode && shown.indexOf(element) === -1) {
        element.remove();
      }
    });
  // a blank page takes the shape of the page before it, as the saved one
  // does, or of the first
  let model = shown.filter(
    (element) => !element.hasAttribute("data-odr-blank"),
  )[0];
  shown.forEach((element, i) => {
    if (!element.hasAttribute("data-odr-blank")) {
      model = element;
      return;
    }
    const size = sizeOf(model);
    if (quarterTurns(slots[i].rotate) % 2 === 1) {
      size.reverse();
    }
    shape(element, size[0], size[1]);
  });
  document.dispatchEvent(new CustomEvent("odr-pages-change"));
}

/// Records a page op, if the arrangement can take it. A page of the source
/// always stays.
function arrange(op: PageChange): boolean {
  const slots = arrangement();
  const count = slots.length;
  const valid = function (i: unknown, end: number): boolean {
    return typeof i === "number" && i % 1 === 0 && i >= 0 && i < end;
  };
  if (!valid(op.index, op.op === "insert" ? count + 1 : count)) {
    throw new RangeError(`odr.annotation: no page ${op.index}`);
  }
  if (op.op === "move" && !valid(op.to, count)) {
    throw new RangeError(`odr.annotation: no page ${op.to}`);
  }
  if (
    op.op === "rotate" &&
    (typeof op.degrees !== "number" || op.degrees % 90 !== 0)
  ) {
    throw new RangeError("odr.annotation: a page turns by 90 degrees");
  }
  if (
    (op.op === "move" && op.to === op.index) ||
    (op.op === "rotate" && op.degrees % 360 === 0)
  ) {
    return false;
  }
  if (
    op.op === "remove" &&
    slots[op.index].blank === undefined &&
    slots.filter((slot) => slot.blank === undefined).length === 1
  ) {
    if (typeof odr.onAnnotationRefused === "function") {
      odr.onAnnotationRefused({ reason: "lastPage", page: op.index });
    }
    return false;
  }
  // the arrangement names every page the document keeps, and this view does
  // not know them all
  if (document.body.hasAttribute("data-odr-partial")) {
    if (typeof odr.onAnnotationRefused === "function") {
      odr.onAnnotationRefused({ reason: "partialDocument", page: op.index });
    }
    return false;
  }
  add(Object.assign(op, { id: nextId++, type: "page" as const }));
  redraw();
  changed();
  return true;
}

function applyOptions() {
  const style = document.documentElement.style;
  style.setProperty("--odr-an-touch", options.touchAction);
  style.setProperty("--odr-an-overscroll", options.overscrollBehavior);
}

/// Fits the runs of the selection layer in @p root to their glyphs by letter
/// spacing, where the `text-justify` that does it is missing: there a run's
/// spaces take all the width it lacks, and a mark sits beside its word.
function fitRuns(root: Element) {
  if (root.getClientRects().length === 0) {
    return;
  }
  const runs = Array.from(
    root.querySelectorAll<HTMLElement>(".sel .sr:not([style])"),
  );
  function widths(): number[] {
    return runs.map((run) => parseFloat(getComputedStyle(run).width));
  }
  const stated = widths();
  runs.forEach((run) => {
    run.style.width = "auto";
  });
  const natural = widths();
  runs.forEach((run, i) => {
    const spacing = (stated[i] - natural[i]) / run.textContent.length;
    run.style.width = "";
    run.style.letterSpacing = `${spacing}px`;
  });
}

function fitChunk(event: Event) {
  const chunk = event.target as Element;
  // any other has no geometry yet
  if (chunk.classList.contains("odr-chunk-near")) {
    fitRuns(chunk);
  }
}

if (!CSS.supports("text-justify", "inter-character")) {
  document.fonts.ready.then(() => {
    document
      .querySelectorAll(".p:not(.odr-chunk), .odr-chunk-near")
      .forEach(fitRuns);
    document.addEventListener("odr-chunk-near", fitChunk);
    document.addEventListener("odr-chunk-filled", fitChunk);
    document.addEventListener("odr-page-change", (event) => {
      const page = document.querySelectorAll(".odr-page")[event.detail.page!];
      if (page !== undefined) {
        fitRuns(page);
      }
    });
  });
}

document.addEventListener("pointerdown", onPointerDown);
document.addEventListener("pointermove", onPointerMove);
document.addEventListener("pointerup", onPointerUp);
document.addEventListener("pointercancel", onPointerUp);
document.addEventListener("selectionchange", () => {
  updateSelecting();
  scheduleMark();
});
window.addEventListener("resize", redraw);
// a page that loads replaces what its empty box held, the marks too
document.addEventListener("odr-chunk-filled", redraw);
applyOptions();

odr.annotation = {
  /// null, "highlight", "underline", "strikeOut", "squiggly", "ink",
  /// "stamp", which needs a stamp set, or "eraser", which takes each mark it
  /// touches whole.
  setTool: arm,
  getTool() {
    return tool;
  },
  /// A tool button: marks a selection once, else arms @p type or disarms
  /// it. @p style is `{color, width}`. Answers the tool left armed.
  press(type, style) {
    if (markOnce(type, style)) {
      return tool;
    }
    if (type && type === tool) {
      arm(null);
    } else {
      applyStyle(style);
      arm(type);
    }
    return tool;
  },
  /// Marks a selection once, as `press` does, else restyles @p type if it is
  /// armed. Answers the tool left armed.
  recolor(type, style) {
    if (!markOnce(type, style) && type && type === tool) {
      applyStyle(style);
    }
    return tool;
  },
  /// DeviceRGB, each component in [0, 1].
  setColor(value) {
    color = rgbOf(value);
  },
  setWidth(value) {
    width = widthOf(value);
  },
  /// What the "stamp" tool places, such as a signature the host keeps:
  /// `{strokes: [[x0, y0, x1, y1, ...], ...]}`, y-down, in any unit, since
  /// only its proportions count. A tap places it, or a drag sizes it; it is
  /// written as ink in the pen's colour and width. It can be dragged and
  /// sized by the handles it shows, which a tap on it brings back, in a
  /// file opened later too. Null disarms it.
  setStamp(value) {
    if (value === null || value === undefined) {
      stamp = null;
      if (tool === "stamp") {
        arm(null);
      }
      return;
    }
    const strokes = value.strokes;
    const valid =
      Array.isArray(strokes) &&
      strokes.length > 0 &&
      strokes.every(
        (s) =>
          Array.isArray(s) &&
          s.length >= 2 &&
          s.length % 2 === 0 &&
          s.every((v) => typeof v === "number" && isFinite(v)),
      );
    if (!valid) {
      throw new Error("odr.annotation: a stamp is strokes of x, y pairs");
    }
    const box = extentOf(strokes);
    stamp = {
      strokes: strokes.map((s) => s.map((v, i) => v - box[i % 2])),
      width: box[2] - box[0],
      height: box[3] - box[1],
    };
  },
  /// Merged into what is set; an unknown key throws.
  setOptions(value) {
    const keys = Object.keys(value || {}) as (keyof AnnotationOptions)[];
    keys.forEach((key) => {
      if (!Object.prototype.hasOwnProperty.call(options, key)) {
        throw new Error(`odr.annotation: unknown option ${key}`);
      }
    });
    keys.forEach(<K extends keyof AnnotationOptions>(key: K) => {
      options[key] = copyArrays(value![key]!);
    });
    applyOptions();
  },
  getOptions() {
    return snapshot(options);
  },
  /// Marks the selection with the armed tool, and answers whether anything
  /// was added. The selection is left standing.
  mark() {
    return markSelection(tool, color, true);
  },
  /// Snapshot of pending annotations, newest last, in page-box points.
  list() {
    return pending.filter(isMark).map(snapshot<Annotation>);
  },
  remove(id) {
    const left = pending.filter((a) => a.id !== id);
    if (left.length < pending.length) {
      commit(left);
      redraw();
      changed();
    }
  },
  /// Takes back the last change, a removed or erased mark too.
  undo() {
    step(past, undone);
  },
  /// Brings back what `undo` took last, until anything else changes.
  redo() {
    step(undone, past);
  },
  /// Drops what is pending and the history with it.
  clear() {
    placing = null;
    erasing = null;
    if (pending.length + past.length + undone.length === 0) {
      redraw();
      return;
    }
    pending = [];
    past = [];
    undone = [];
    redraw();
    changed();
  },
  /// The pages in order: `{page, rotate}` for a page of the document, its
  /// `data-odr-page`, or `{blank: true, rotate}`; `rotate` is the degrees
  /// clockwise turned here. The page ops take an index into this list,
  /// count in `onAnnotationChange` and undo like a mark; each answers
  /// whether it changed anything.
  getPages() {
    return arrangement().map((slot) =>
      slot.blank === undefined
        ? { page: slot.page, rotate: slot.rotate }
        : { blank: true, rotate: slot.rotate },
    );
  },
  /// Not the last page of the document's own, which `onAnnotationRefused`
  /// tells.
  removePage(index) {
    return arrange({ op: "remove", index });
  },
  /// @p to is the index the page ends at.
  movePage(index, to) {
    return arrange({ op: "move", index, to });
  },
  /// @p degrees clockwise, a multiple of 90; 90 when unstated.
  rotatePage(index, degrees) {
    return arrange({
      op: "rotate",
      index,
      degrees: degrees === undefined ? 90 : degrees,
    });
  },
  /// A blank page at @p index, the shape of the page before it.
  insertPage(index) {
    return arrange({ op: "insert", index });
  },
  /// The payload `PdfFile::annotate` takes, in pdf user space.
  /// Version 2, with the pages to keep in order, once a page op has run.
  getAnnotations() {
    const arranged = pending.some(isPageOp);
    const kept = odr.annotation!.getPages();
    const shown = kept.map((slot: Partial<KeptPage>) => slot.page);
    const payload: Payload = {
      version: arranged ? 2 : 1,
      annotations: pending
        .filter(
          (a): a is PendingMark | Erasure =>
            !isPageOp(a) && shown.indexOf(a.page) !== -1,
        )
        .map((a) => {
          if (a.type === "erase") {
            return {
              page: a.page,
              type: "erase",
              reference: a.saved.split(" ").map(Number),
            };
          }
          const page = pageOf(a.page)!;
          if (a.type === "ink") {
            return {
              page: a.page,
              type: "ink",
              stamp: a.stamp === true,
              strokes: a.strokes.map((s) => {
                const out: number[] = [];
                for (let i = 0; i < s.length; i += 2) {
                  const p = toUserSpace(page, s[i], s[i + 1]);
                  out.push(p[0], p[1]);
                }
                return out;
              }),
              width: a.width,
              color: a.color,
            };
          }
          return {
            page: a.page,
            type: a.type,
            quads: a.boxes.map((b) => {
              // upper-left, upper-right, lower-left, lower-right
              const ul = toUserSpace(page, b[0], b[1]);
              const ur = toUserSpace(page, b[2], b[1]);
              const ll = toUserSpace(page, b[0], b[3]);
              const lr = toUserSpace(page, b[2], b[3]);
              return [ul[0], ul[1], ur[0], ur[1], ll[0], ll[1], lr[0], lr[1]];
            }),
            color: a.color,
          };
        }),
    };
    if (arranged) {
      payload.pages = kept;
    }
    return JSON.stringify(payload);
  },
};
