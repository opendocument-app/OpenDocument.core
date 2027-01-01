// Where the caret and the selection are: a place is a run and an offset into
// its text, or a paragraph that holds none.

import { elementOf } from "../dom.ts";
import type { Boundary } from "../odr.ts";
import {
  breaksOf,
  FIELD,
  fieldOf,
  isListBox,
  LINE,
  lineBoxOf,
  MARKER,
  paragraphAfter,
  paragraphBeside,
  paragraphOf,
  runOf,
  runsOf,
  trailingBreakOf,
} from "./model.ts";
import type { Edge, Place, RunEdge, RunPlace, Span } from "./model.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

/// What states the ranges an event is about, none where it has no such.
type RangeSource = Partial<Pick<InputEvent, "getTargetRanges">>;

export function isCollapsed(at: Span) {
  return samePlace(at.start, at.end);
}

export function samePlace(a: Place | null, b: Place | null) {
  return (
    a !== null &&
    a.run === b?.run &&
    a.offset === b.offset &&
    a.paragraph === b.paragraph
  );
}

/// Selects from @p anchor to @p focus and leaves the focus where it is: Chrome
/// focuses what the selection is in.
export function selectUnfocused(anchor: Boundary, focus: Boundary) {
  const focused = document.activeElement as HTMLElement | null;
  window.getSelection()!.setBaseAndExtent(...anchor, ...focus);
  if (focused !== document.activeElement) {
    focused?.focus({ preventScroll: true });
  }
}

/// What a caret at @p place covers: nothing.
export function caretSpan(place: Place): Span {
  return { start: place, end: place };
}

export function startOf(run: HTMLElement): RunPlace {
  return { run, offset: 0, paragraph: paragraphOf(run)! };
}

export function endOf(run: HTMLElement): RunPlace {
  return { run, offset: run.textContent.length, paragraph: paragraphOf(run)! };
}

/// The place in @p paragraph that is in none of its runs.
export function besideRuns(paragraph: HTMLElement): Place {
  return { run: null, offset: 0, paragraph };
}

/// The run whose look text at @p place takes: the one before it in its
/// paragraph, else the first after it. One in a link gives none.
export function lookAt(place: Place): HTMLElement | null {
  if (place.run !== null) {
    return place.run;
  }
  const runs = runsOf(place.paragraph).filter(
    (run) => run.closest("a") === null,
  );
  const after = place.after;
  const before = runs.filter(
    (run) =>
      after === undefined ||
      (after !== null &&
        (run.compareDocumentPosition(after) &
          Node.DOCUMENT_POSITION_PRECEDING) ===
          0),
  );
  return before.pop() ?? runs[0] ?? null;
}

/// Whether @p place, which is in no run, has something that shows after it.
export function leadsOn(place: Place) {
  return (
    place.run === null &&
    place.after !== undefined &&
    // spares the range, for the reason `trailingBreakOf` has
    (place.after === null ||
      place.after !== trailingBreakOf(place.paragraph)) &&
    shows(gapOf(place.paragraph, place.after, null))
  );
}

/// The end of the last run of @p paragraph, else the place beside its runs.
export function endOfText(paragraph: HTMLElement): Place {
  const last = runsOf(paragraph).pop();
  return last === undefined ? besideRuns(paragraph) : endOf(last);
}

/// The text node of @p run a range can point into, made where it has none.
function textNodeOf(run: HTMLElement) {
  let node = run.firstChild;
  if (node?.nodeType !== 3) {
    node = run.insertBefore(document.createTextNode(""), run.firstChild);
  }
  return node as Text;
}

/// The DOM point of @p place, which is in a run.
export function pointIn(place: Pick<RunPlace, "run" | "offset">): Boundary {
  const node = textNodeOf(place.run);
  return [node, Math.max(0, Math.min(place.offset, node.data.length))];
}

/// The offset into @p run's text that (@p container, @p offset) names. The
/// browser counts characters inside a text node and children inside an
/// element, either of which may sit under a nested wrapper.
export function offsetInRun(run: Element, container: Node, offset: number) {
  let counted = 0;
  if (container.nodeType === 1) {
    let child = container.firstChild;
    for (let i = 0; i < offset && child !== null; ++i) {
      counted += child.textContent!.length;
      child = child.nextSibling;
    }
  } else {
    counted = offset;
  }
  for (let node = container; node !== run; node = node.parentNode!) {
    for (
      let previous = node.previousSibling;
      previous !== null;
      previous = previous.previousSibling
    ) {
      counted += previous.textContent!.length;
    }
  }
  return counted;
}

/// Where an edit lands, in the terms an operation is written in: a run and
/// an offset into its text. Null outside every run and every paragraph. A
/// point in a field is the field's edge on the @p side of the range, `"end"`
/// or the start.
export function placeOf(
  container: Node,
  offset: number,
  side: "start" | "end",
): Place | null {
  const field = fieldOf(container);
  if (field !== null) {
    container = field.parentNode!;
    offset = Array.from(container.childNodes).indexOf(field);
    if (side === "end") {
      offset += 1;
    }
  }
  const run = runOf(container);
  if (run !== null) {
    return {
      run,
      offset: offsetInRun(run, container, offset),
      paragraph: paragraphOf(run)!,
    };
  }

  const paragraph = paragraphOf(container);
  if (paragraph === null) {
    return null;
  }
  const runs = runsOf(paragraph);
  if (runs.length === 0 && !holdsField(gapOf(paragraph, null, null))) {
    return besideRuns(paragraph);
  }
  const point = pointAt(container, offset, paragraph);
  let before = null;
  let after = null;
  for (const each of runs) {
    if (point.comparePoint(each, 0) >= 0) {
      after = each;
      break;
    }
    before = each;
  }
  // between the runs: the end of the run before, else the start of the run
  // after, where nothing but wrappers and the line box lies between; past
  // everything, the paragraph's end, where a new run goes. A point farther
  // from every run names no place an operation can.
  if (before !== null) {
    point.setStartAfter(before);
    if (!holdsContent(point)) {
      return endOf(before);
    }
    point.collapse(false);
  }
  if (after !== null) {
    point.setEndBefore(after);
    if (!holdsContent(point)) {
      return startOf(after);
    }
    point.collapse(true);
  }
  point.setEnd(paragraph, paragraph.childNodes.length);
  return holdsContent(point) ? null : besideRuns(paragraph);
}

/// (@p container, @p offset) in @p paragraph as a collapsed range. Chrome
/// states a point inside a picture, which stands for its edge.
function pointAt(container: Node, offset: number, paragraph: Element) {
  const point = document.createRange();
  point.setStart(container, offset);
  const picture = pictureOf(container, paragraph);
  if (picture !== null) {
    const lead = document.createRange();
    lead.setStart(picture, 0);
    lead.setEnd(container, offset);
    if (lead.cloneContents().childNodes.length === 0) {
      point.setStartBefore(picture);
    } else {
      point.setStartAfter(picture);
    }
    point.collapse(true);
  }
  return point;
}

/// Where text goes in at a point beside the runs of @p paragraph.
export interface Opening {
  /// What an operation can name that ends last before the point, null for
  /// nothing.
  after: HTMLElement | null;
  /// Whether nothing shows past the point.
  last: boolean;
  /// Whether nothing shows between `after` and the point.
  exact: boolean;
}

/// Where text at (@p container, @p offset) in @p paragraph goes in.
export function openingAt(
  container: Node,
  offset: number,
  paragraph: HTMLElement,
): Opening {
  const point = pointAt(container, offset, paragraph);
  const named = Array.from(
    paragraph.querySelectorAll<HTMLElement>("[data-odr-id]"),
  ).filter(
    (element) =>
      // what a drawing holds goes with it
      element.parentElement!.closest("[data-odr-id]:not(a):not(x-s)") ===
        paragraph &&
      point.comparePoint(
        element.parentNode!,
        Array.from(element.parentNode!.childNodes).indexOf(element) + 1,
      ) <= 0,
  );
  const after = named.pop() ?? null;
  const gap = gapOf(paragraph, after, null);
  gap.setEnd(point.startContainer, point.startOffset);
  const rest = gapOf(paragraph, after, null);
  rest.setStart(point.startContainer, point.startOffset);
  return { after, last: !shows(rest), exact: !shows(gap) };
}

/// Whether a browser writes into the text beside @p run, which holds none.
export function besideText(run: HTMLElement) {
  const paragraph = paragraphOf(run)!;
  const runs = runsOf(paragraph);
  const at = runs.indexOf(run);
  const holds = (each: HTMLElement) => each.textContent !== "";
  const before = runs.slice(0, at).filter(holds).pop();
  const after = runs.slice(at).find(holds);
  // not into a link from outside
  return (
    (before !== undefined &&
      before.closest("a") === null &&
      !shows(gapOf(paragraph, before, run))) ||
    (after !== undefined &&
      after.closest("a") === null &&
      !shows(gapOf(paragraph, run, after)))
  );
}

/// @p range as the paragraph boundary it alone covers: from past all one
/// paragraph holds to before all the next holds, as Chrome states a delete
/// key there. Null for any other range.
function boundaryOf(range: AbstractRange) {
  const from = paragraphOf(range.startContainer);
  const to = paragraphOf(range.endContainer);
  if (
    from === null ||
    to === null ||
    from.hidden ||
    paragraphAfter(from) !== to
  ) {
    return null;
  }
  const tail = pointAt(range.startContainer, range.startOffset, from);
  tail.setEnd(from, from.childNodes.length);
  const head = pointAt(range.endContainer, range.endOffset, to);
  head.setStart(to, 0);
  if (holdsContent(tail) || holdsContent(head)) {
    return null;
  }
  return boundaryBetween(from, to);
}

/// Whether @p range holds content or a picture, which may have no address.
function shows(range: Range) {
  return (
    holdsContent(range) || range.cloneContents().querySelector("img") !== null
  );
}

/// Whether @p paragraph shows nothing but its marker and line box.
export function showsNothing(paragraph: HTMLElement) {
  // without a range, for the reason `trailingBreakOf` has
  if (paragraph.childNodes.length === 1 && lineBoxOf(paragraph) !== null) {
    return true;
  }
  return !shows(gapOf(paragraph, null, null));
}

/// Whether nothing shows in @p paragraph ahead of the caret, which is in it
/// and not in a run.
export function leadsNothing(paragraph: HTMLElement) {
  const selection = window.getSelection()!;
  if (selection.rangeCount === 0 || !paragraph.contains(selection.focusNode)) {
    return showsNothing(paragraph);
  }
  const ahead = document.createRange();
  ahead.setStart(paragraph, 0);
  ahead.setEnd(selection.focusNode!, selection.focusOffset);
  return !shows(ahead);
}

/// The boundary between the paragraph @p from and the next, @p to. Either
/// may hold no run where it shows nothing, as Enter at a paragraph's end
/// leaves one; null where one holds content no run carries.
export function boundaryBetween(from: HTMLElement, to: HTMLElement) {
  const last = runsOf(from).pop();
  const first = runsOf(to)[0];
  if (
    (last === undefined && !showsNothing(from)) ||
    (first === undefined && !showsNothing(to))
  ) {
    return null;
  }
  return paragraphBoundary(
    { run: last ?? null, paragraph: from },
    { run: first ?? null, paragraph: to },
  );
}

/// The picture in @p paragraph that @p node sits in, or null.
export function pictureOf(node: Node, paragraph: Element) {
  let element = elementOf(node) as HTMLElement | null;
  while (element !== null && element !== paragraph) {
    if (removableWhole(element)) {
      return element;
    }
    element = element.parentElement;
  }
  return null;
}

/// What lies in @p paragraph between the runs @p before and @p after; a
/// null one is the paragraph's edge.
export function gapOf(
  paragraph: HTMLElement,
  before: HTMLElement | null,
  after: HTMLElement | null,
) {
  return rangeBetween({ run: before, paragraph }, { run: after, paragraph });
}

/// What lies between @p run and the run beside it on the @p direction side,
/// or its paragraph's edge where it is the last that way.
export function besideOf(run: HTMLElement, direction: number) {
  const paragraph = paragraphOf(run)!;
  const runs = runsOf(paragraph);
  const next = runs[runs.indexOf(run) + direction];
  return direction < 0
    ? gapOf(paragraph, next ?? null, run)
    : gapOf(paragraph, run, next ?? null);
}

/// @p range's contents, without what matches @p selector.
export function contentsOf(range: Range, selector: string) {
  const fragment = range.cloneContents();
  for (const dropped of fragment.querySelectorAll(selector)) {
    dropped.remove();
  }
  return fragment;
}

/// Whether @p range holds a field, whole or in part.
export function holdsField(range: Range) {
  return range.cloneContents().querySelector(FIELD) !== null;
}

/// Whether @p range holds what a caret does not pass silently: text, a
/// field, something addressed such as a picture, or a line break. A marker,
/// a line over the text and the line box a paragraph ends with do not count.
export function holdsContent(range: Range) {
  const fragment = contentsOf(range, `${MARKER},${LINE}`);
  if (
    /\S/.test(fragment.textContent) ||
    // chromium before 88 takes one simple selector in `:not`
    fragment.querySelector(
      `${FIELD},x-s[data-odr-id]:not(:empty),[data-odr-id]:not(x-s)`,
    ) !== null
  ) {
    return true;
  }
  const paragraph = paragraphOf(range.commonAncestorContainer);
  const breaks = paragraph === null ? [] : paragraph.querySelectorAll("br");
  for (const line of breaks) {
    if (line !== paragraph!.lastChild && range.intersectsNode(line)) {
      return true;
    }
  }
  return false;
}

/// What lies between the places @p start and @p end; one without a run is
/// its paragraph's edge.
export function rangeBetween(start: Edge, end: Edge) {
  const between = document.createRange();
  if (start.run === null) {
    between.setStart(start.paragraph, 0);
  } else {
    between.setStartAfter(start.run);
  }
  if (end.run === null) {
    between.setEnd(end.paragraph, end.paragraph.childNodes.length);
  } else {
    between.setEndBefore(end.run);
  }
  return between;
}

/// @p start, or where it lies in text the document hides, the next run that
/// shows, up to @p end: what is typed there would not show.
function shownStart(start: Place, end: Place): Place {
  if (!start.run?.hidden) {
    return start;
  }
  const runs = runsOf(start.paragraph);
  const at = runs.indexOf(start.run);
  if (samePlace(start, end)) {
    const shows = (run: HTMLElement) => !run.hidden;
    const next = runs.slice(at).find(shows);
    if (next !== undefined) {
      return startOf(next);
    }
    const last = runs.slice(0, at).filter(shows).pop();
    return last === undefined ? start : endOf(last);
  }
  let step: RunEdge | null = start;
  while (step !== null && step.run.hidden && step.run !== end.run) {
    step = runBeside(step.run, 1);
  }
  return step === null || step.run.hidden ? start : startOf(step.run);
}

/// The line break @p stated covers with nothing else a reader sees, as
/// Chrome states a delete key beside one; else null.
function lineBreakIn(stated: AbstractRange) {
  // an event states a `StaticRange`, which cannot clone what it covers
  const range = document.createRange();
  range.setStart(stated.startContainer, stated.startOffset);
  range.setEnd(stated.endContainer, stated.endOffset);
  const paragraph = paragraphOf(range.commonAncestorContainer);
  if (paragraph === null || range.collapsed) {
    return null;
  }
  const fragment = range.cloneContents();
  if (fragment.textContent !== "") {
    return null;
  }
  // a run the range only touches comes along as an empty copy
  const shown = Array.from(
    fragment.querySelectorAll(`[data-odr-id],img,${FIELD}`),
  ).filter(
    (element) => element.nodeName !== "X-S" || element.textContent !== "",
  );
  if (shown.length !== 1 || shown[0].nodeName !== "BR") {
    return null;
  }
  return (
    breaksOf(paragraph).find((lineBreak) => range.intersectsNode(lineBreak)) ??
    null
  );
}

// The text a range reaches over: a run, a wrapper around one, a paragraph of
// them, and the line box.
const reachable: Record<string, number> = {
  "X-S": 1,
  A: 1,
  "X-P": 1,
  BR: 1,
  WBR: 1,
};

/// Whether a range can take @p element away whole: it carries an address, so
/// `removeElement` can name it, and holds no run to orphan. A picture is one,
/// and a comment, whose text no range from outside reaches; a text box is
/// not.
export function removableWhole(element: Element) {
  return (
    element.getAttribute("data-odr-id") !== null &&
    (element.tagName === "X-ANNOTATION" ||
      (element.tagName !== "X-S" &&
        element.tagName !== "X-P" &&
        element.querySelector("x-s[data-odr-id]") === null))
  );
}

/// Whether everything between the places @p start and @p end is text, or
/// sits in something the range takes away whole.
export function coversOnlyText(start: Edge, end: Edge) {
  const fragment = rangeBetween(start, end).cloneContents();
  const nodes = fragment.querySelectorAll("*");
  for (const node of nodes) {
    if (!reaches(node, fragment)) {
      return false;
    }
  }
  return true;
}

/// Whether @p element is text, or sits in something taken away whole.
function reaches(element: Element, fragment: DocumentFragment) {
  if (reachable[element.tagName] === 1 || isListBox(element)) {
    return true;
  }
  for (
    let at: Node | null = element;
    at !== null && at !== fragment;
    at = at.parentNode
  ) {
    if (removableWhole(at as Element)) {
      return true;
    }
  }
  return false;
}

/// The paragraphs strictly between @p first and @p last, or null where
/// something that is not a paragraph lies between them - a table, or a
/// drawing anchored beside them rather than inside one.
export function paragraphsBetween(first: HTMLElement, last: HTMLElement) {
  const result: HTMLElement[] = [];
  for (let at = paragraphAfter(first); at !== last; at = paragraphAfter(at)) {
    if (at === null || at.getAttribute("data-odr-id") === null) {
      return null;
    }
    result.push(at);
  }
  return result;
}

/// The run beside @p run on the @p direction side, in the paragraph beside
/// where @p run is the last that way; null for none.
export function runBeside(run: HTMLElement, direction: number): RunEdge | null {
  const paragraph = paragraphOf(run)!;
  const runs = runsOf(paragraph);
  const next = runs[runs.indexOf(run) + direction];
  if (next !== undefined) {
    return { run: next, paragraph };
  }
  const other = paragraphBeside(paragraph, direction, true);
  if (other === null) {
    return null;
  }
  const beyond = runsOf(other);
  const nearest = direction < 0 ? beyond.pop() : beyond[0];
  return nearest === undefined ? null : { run: nearest, paragraph: other };
}

/// @p place with the line break or picture @p object for a delete key to
/// take.
export function takingObject(place: Place, object: HTMLElement): Span {
  return { ...caretSpan(place), object };
}

/// The paragraph boundary between the last run @p from of one paragraph and
/// the first run @p to of the next, which a delete key takes alone: what
/// either paragraph holds beside it, a picture too, moves with the merge.
export function paragraphBoundary(from: Edge, to: Edge): Span {
  return {
    start: from.run === null ? besideRuns(from.paragraph) : endOf(from.run),
    end: to.run === null ? besideRuns(to.paragraph) : startOf(to.run),
    boundary: true,
  };
}

/// The paragraphs @p at reaches, in document order; null where one between
/// its ends cannot be named.
export function paragraphsAt(at: Span): HTMLElement[] | null {
  const first = at.start.paragraph;
  const last = at.end.paragraph;
  if (first === null || last === null) {
    return null;
  }
  if (first === last) {
    return [first];
  }
  const between = paragraphsBetween(first, last);
  return between === null ? null : [first].concat(between, [last]);
}

export class Caret extends Part<DocumentEditor> {
  // in the document, whose changes move it
  private last: Range | null = null;

  /// Remembers the end of @p at for when nothing is selected any more.
  keep(at: Span | null) {
    if (at === null) {
      return;
    }
    const run = at.end.run;
    const node = run?.firstChild ?? run ?? at.end.paragraph;
    this.last = document.createRange();
    this.last.setStart(
      node,
      node.nodeType === 3 ? Math.min(at.end.offset, (node as Text).length) : 0,
    );
  }

  /// The end of the last selection, null where it is gone.
  lastSpan(): Span | null {
    const last = this.last;
    if (last === null || !this.owner.model.root.contains(last.startContainer)) {
      return null;
    }
    const place = placeOf(last.startContainer, last.startOffset, "start");
    return place === null ? null : caretSpan(place);
  }

  placeCaret(run: HTMLElement, offset: number) {
    const range = document.createRange();
    range.setStart(...pointIn({ run, offset }));
    range.collapse(true);
    this.owner.model.selectSource(range);
  }

  /// Selects from the start of @p marked's first run to the end of its last.
  selectRange(marked: Span) {
    const range = document.createRange();
    if (marked.start.run === null) {
      range.setStart(marked.start.paragraph, 0);
    } else {
      range.setStart(textNodeOf(marked.start.run), 0);
    }
    if (marked.end.run === null) {
      range.setEnd(marked.end.paragraph, 0);
    } else {
      const end = textNodeOf(marked.end.run);
      range.setEnd(end, end.data.length);
    }
    this.owner.model.selectSource(range);
  }

  /// The range an event states, or the selection where it states none - which
  /// is what a browser lacking `getTargetRanges` leaves us.
  spanOf(event: RangeSource): Span | null {
    const ranges =
      typeof event.getTargetRanges === "function"
        ? event.getTargetRanges()
        : [];
    let range: Range | StaticRange | null | undefined =
      ranges.length === 1 ? ranges[0] : undefined;
    if (range === undefined) {
      const selection = this.context.selection();
      if (selection === null || selection.rangeCount === 0) {
        return null;
      }
      range = selection.getRangeAt(0);
    }
    const view = this.owner.model.viewAdapter();
    if (view) {
      range = view.inputRange(range);
      if (!range) {
        return null;
      }
    }
    const joined = boundaryOf(range);
    if (joined !== null) {
      return joined;
    }
    const start = placeOf(range.startContainer, range.startOffset, "start");
    const end = placeOf(range.endContainer, range.endOffset, "end");
    const lineBreak = lineBreakIn(range);
    if (lineBreak !== null) {
      const beside = start ?? end;
      return beside === null ? null : takingObject(beside, lineBreak);
    }
    if (start === null || end === null) {
      return null;
    }
    const shown = shownStart(start, end);
    return { start: shown, end: samePlace(start, end) ? shown : end };
  }

  /// The picture or drawing @p range covers whole, with no text beside it;
  /// null for any other range.
  private frameOf(range: Range) {
    const fragment = range.cloneContents();
    if (fragment.textContent !== "") {
      return null;
    }
    // the edges of the runs and paragraphs around it are cloned too
    const whole = Array.from(fragment.querySelectorAll("[data-odr-id]")).filter(
      (element) => element.tagName !== "X-S" && element.tagName !== "X-P",
    );
    if (
      whole.length === 0 ||
      !whole.every((element) => whole[0].contains(element))
    ) {
      return null;
    }
    const frame = this.owner.model.addressed(
      whole[0].getAttribute("data-odr-id"),
    );
    return frame !== null && removableWhole(frame) ? frame : null;
  }

  /// The object @p range holds and nothing else: a picture, a frame on a
  /// slide or a table, which takes along the frame it is all of, as
  /// `Document::remove` does; null for any other range.
  wholeIn(range: Range): HTMLElement | null {
    const picture = this.frameOf(range);
    if (picture !== null) {
      return picture;
    }
    const node = range.startContainer;
    const element = node.childNodes[range.startOffset] as HTMLElement;
    if (
      range.endContainer !== node ||
      range.endOffset !== range.startOffset + 1 ||
      element?.nodeType !== 1 ||
      element.getAttribute("data-odr-id") === null ||
      element.tagName === "X-S" ||
      element.tagName === "X-P" ||
      (element.tagName === "A" && element.querySelector("x-s") !== null)
    ) {
      return null;
    }
    const frame = element.parentElement!;
    const held = Array.from(frame.children).filter(
      (child) => !child.matches(".odr-frame-handles"),
    );
    return frame.getAttribute("data-odr-id") !== null &&
      frame.tagName !== "X-P" &&
      held.length === 1
      ? frame
      : element;
  }

  /// What the local selection holds whole, null for none.
  selectedWhole() {
    const selection = this.context.selection();
    if (selection === null || selection.isCollapsed) {
      return null;
    }
    const view = this.owner.model.viewAdapter();
    let range: Range | null = selection.getRangeAt(0);
    range = view ? view.inputRange(range) : range;
    return range ? this.wholeIn(range) : null;
  }

  /// The object the selection holds whole where @p at, what it covers, names no
  /// run: alone in its paragraph it has none beside it.
  objectAt(at: Span | null) {
    return at === null ||
      (at.object === undefined &&
        at.boundary !== true &&
        at.start.run === null &&
        samePlace(at.start, at.end))
      ? this.selectedWhole()
      : null;
  }

  /// Selects @p element whole, so Delete takes it away.
  selectWhole(element: Element) {
    const view = this.owner.model.viewAdapter();
    if (view) {
      view.selectWhole(element);
      return;
    }
    const range = document.createRange();
    range.selectNode(element);
    window.getSelection()!.removeAllRanges();
    window.getSelection()!.addRange(range);
  }

  /// The element the selection starts in that matches @p selector, null for
  /// none in the document.
  selectedIn(selector: string) {
    const selection = this.context.selection();
    let node = selection === null ? null : selection.anchorNode;
    const view = this.owner.model.viewAdapter();
    if (view && node !== null) {
      const point = view.sourceBoundary(
        view.sourcePoint(node, selection!.anchorOffset),
      );
      node = point?.[0] ?? null;
    }
    const found = elementOf(node)?.closest<HTMLElement>(selector) ?? null;
    return found !== null && this.owner.model.root.contains(found)
      ? found
      : null;
  }
}
