// Slides, tables, pictures and comments, the selections of the other
// participants, and what the editor offers `odr.editing`.

import { odr } from "../odr.ts";
import type { Boundary, Point, Refusal, ShownSelection } from "../odr.ts";
import type {
  EditGesture,
  EditSelection,
  ElementId,
  FormatKey,
  FrameSelection,
  InsertCommentRequest,
  InsertImageRequest,
  InsertSlideRequest,
  InsertTableLinesRequest,
  InsertTableRequest,
  InsertTextBoxRequest,
  MoveSlideRequest,
  RemoveSlideRequest,
  SlideSelection,
  TextSelection,
} from "../../page-api";
import {
  root,
  viewAdapter,
  withView,
  plainView,
  selectSource,
  idOf,
  pageIdOf,
  paragraphOf,
  runsOf,
  addressed,
  offers,
  pixels,
  centimetres,
  outOfScope,
  refuse,
  FIXED_LENGTH,
  pages,
  selectedPage,
} from "./model.ts";
import type { SelectionView } from "./model.ts";
import {
  isCollapsed,
  placeOf,
  leadsNothing,
  gapOf,
  holdsContent,
  rangeOf,
  removableWhole,
  wholeIn,
  selectWhole,
  selectedIn,
} from "./caret.ts";
import type { Place, Span } from "./caret.ts";
import { listOf } from "./lists.ts";
import {
  byId,
  insertImage,
  insertAnnotation,
  placeImage,
  insertStroke,
  removeElement,
  slideTemplates,
  slideInsertion,
  slideRemoval,
  slideMove,
  textBoxInsertion,
} from "./steps.ts";
import type { Box, Picture, Step } from "./steps.ts";
import {
  insertTableBefore,
  tableGrid,
  insertRowsAt,
  insertColumnsAt,
  deleteCellsAt,
} from "./tables.ts";
import {
  done,
  undone,
  perform,
  takeBack,
  applyAgain,
  sent,
  applyRemote,
  inverseOf,
  redoOf,
  operations,
} from "./session.ts";
import {
  properties,
  paragraphKeys,
  paragraphsAt,
  dropPending,
  format,
  shiftIndent,
  toggle,
  reportSelection,
  modelOf,
  markSelectedFrame,
  markActiveFrame,
  markFrames,
  listenToFormat,
} from "./format.ts";
import {
  splitAt,
  insertAt,
  restore,
  finishComposition,
  recordWritten,
  listenToInput,
} from "./input.ts";
import { state } from "./state.ts";

// -------------------------------------------------------------- structure

/// What holds the text of a text document, or null.
function textRoot() {
  return document.querySelector("[data-odr-pagination]");
}

/// The paragraph shown in @p text a line drawn from @p event on hangs on:
/// the nearest one, not of a comment or a text box, nor one that goes on from
/// the page before: a line is placed from where its paragraph starts.
function nearestParagraph(
  text: Element,
  event: MouseEvent,
): HTMLElement | null {
  const view = viewAdapter();
  let nearest: HTMLElement | null = null;
  let least = Infinity;
  text
    .querySelectorAll<HTMLElement>(
      view ? "x-p[data-odr-source-id]" : "x-p[data-odr-id]",
    )
    .forEach((paragraph) => {
      const box = paragraph.getBoundingClientRect();
      if (
        box.height === 0 ||
        paragraph.closest("aside,.odr-text-frame") !== null ||
        (view && view.mapping(paragraph)!.start > 0)
      ) {
        return;
      }
      const away = Math.hypot(
        Math.max(box.left - event.clientX, 0, event.clientX - box.right),
        Math.max(box.top - event.clientY, 0, event.clientY - box.bottom),
      );
      if (away < least) {
        nearest = paragraph;
        least = away;
      }
    });
  return nearest;
}

/// Whether any of @p page is in the viewport.
function inView(page: Element) {
  if (page.getClientRects().length === 0) {
    return false;
  }
  const box = odr.getViewportRect
    ? odr.getViewportRect(page)!
    : page.getBoundingClientRect();
  return box.bottom > 0 && box.top < window.innerHeight;
}

/// The page a gesture without one takes: the selected one, else the current
/// one. A selection can stay behind on a slide the reader scrolled away
/// from, or that `single` no longer shows.
function gesturePage() {
  const selected = selectedPage();
  if (selected !== null && inView(selected)) {
    return selected;
  }
  const index = typeof odr.getPage === "function" ? odr.getPage() : null;
  return (index === null ? selected : pages()[index]) || null;
}

/// A box in the middle of @p page, two thirds as wide.
function defaultBox(page: Element): Box {
  const style = getComputedStyle(page);
  const width = parseFloat(style.width);
  const height = parseFloat(style.height);
  const boxWidth = (width * 2) / 3;
  const boxHeight = Math.min(height / 4, 96);
  function cm(pixels: number) {
    return `${Math.round((pixels / 96) * 254) / 100}cm`;
  }
  return {
    x: cm((width - boxWidth) / 2),
    y: cm((height - boxHeight) / 2),
    width: cm(boxWidth),
    height: cm(boxHeight),
  };
}

/// Puts the caret into the first paragraph of @p element, if it holds one.
function caretInto(element: Element) {
  const paragraph = element.querySelector<HTMLElement>("x-p[data-odr-id]");
  if (paragraph !== null) {
    restore({ run: null, paragraph, offset: 0 });
  }
}

/// Whether a structural edit may go ahead; @p insert names what it puts
/// in, which the file has to take.
function structureAllowed(detail: Refusal, insert?: string) {
  recordWritten();
  if (!odr.editing.isEnabled()) {
    return false;
  }
  if (odr.editing.scope() === "paragraph") {
    odr.editing.refuse("outOfScope", detail);
    return false;
  }
  if (insert !== undefined && !offers("data-odr-inserts", insert)) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  return true;
}

/// A slide of the @p layout -th template at @p index among the slides;
/// without an index, after `gesturePage`, else last.
function insertSlide(request: InsertSlideRequest) {
  const layout = request.layout === undefined ? 0 : request.layout;
  const detail = { layout };
  if (!structureAllowed(detail)) {
    return false;
  }
  const all = pages();
  const selected = gesturePage();
  const index =
    request.index !== undefined
      ? request.index
      : selected !== null
        ? all.indexOf(selected) + 1
        : all.length;
  const template = slideTemplates()[layout];
  if (
    template === undefined ||
    all.length === 0 ||
    typeof index !== "number" ||
    index < 0 ||
    index > all.length ||
    index !== Math.floor(index)
  ) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }

  state.gesture += 1;
  const slide = perform(slideInsertion(index, layout)).slide;
  // under a single-page layout, the slide becomes the one shown
  if (odr.chunks !== undefined) {
    odr.chunks.show(slide);
  }
  slide.scrollIntoView({ block: "nearest" });
  caretInto(slide);
  return true;
}

/// The slide a removal or a move takes: the @p page -th, else `gesturePage`.
/// Null on a page without slide templates, which is no presentation or a view
/// of one slide.
function slideOf(request: RemoveSlideRequest) {
  if (slideTemplates().length === 0) {
    return null;
  }
  const slide =
    request.page === undefined ? gesturePage() : pages()[request.page];
  return slide === undefined ? null : slide;
}

/// Removes the @p page -th slide, else `gesturePage`.
function removeSlide(request: RemoveSlideRequest) {
  const detail = { page: request.page === undefined ? null : request.page };
  if (!structureAllowed(detail)) {
    return false;
  }
  const slide = slideOf(request);
  if (slide === null) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  if (pages().length === 1) {
    odr.editing.refuse("lastPage", detail);
    return false;
  }

  state.gesture += 1;
  const neighbour = slide.nextElementSibling || slide.previousElementSibling;
  perform(slideRemoval(slide));
  if (neighbour !== null && neighbour.hasAttribute("data-odr-page")) {
    caretInto(neighbour);
  }
  return true;
}

/// The index of the slide a gesture without one takes; null for none.
function currentSlide() {
  const slide = slideOf({});
  return slide === null ? null : pages().indexOf(slide);
}

/// Puts the @p page -th slide, else `gesturePage`, at @p index among the
/// slides, counted after the move, or @p by places from where it is.
function moveSlide(request: MoveSlideRequest) {
  const detail: Refusal = {
    page: request.page === undefined ? null : request.page,
    index: request.index === undefined ? null : request.index,
  };
  if (request.by !== undefined) {
    detail.by = request.by;
  }
  if (!structureAllowed(detail)) {
    return false;
  }
  const slide = slideOf(request);
  const all: (HTMLElement | null)[] = pages();
  const from = all.indexOf(slide);
  const index = request.by === undefined ? request.index : from + request.by;
  if (
    slide === null ||
    (request.by !== undefined && request.index !== undefined) ||
    typeof index !== "number" ||
    index < 0 ||
    index >= all.length ||
    index !== Math.floor(index)
  ) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  if (from === index) {
    return true;
  }

  state.gesture += 1;
  perform(slideMove(slide, index));
  // under a single-page layout, the slide becomes the one shown
  if (odr.chunks !== undefined) {
    odr.chunks.show(slide);
  }
  slide.scrollIntoView({ block: "nearest" });
  // the next gesture is the same slide's, also where it has no text
  window.getSelection()!.collapse(slide, 0);
  caretInto(slide);
  return true;
}

/// A text box on the @p page -th page, else `gesturePage`, at @p x and @p y
/// and @p width by @p height, each a CSS length in a fixed unit; without any
/// of the four, `defaultBox`.
function insertTextBox(request: InsertTextBoxRequest) {
  const detail = { page: request.page === undefined ? null : request.page };
  if (!structureAllowed(detail)) {
    return false;
  }
  const page =
    request.page === undefined ? gesturePage() : pages()[request.page];
  const template = document.querySelector("template.odr-text-box-template");
  const placed = (["x", "y", "width", "height"] as const).some(
    (key) => request[key] !== undefined,
  );
  const box = placed || !page ? request : defaultBox(page);
  const lengths = [box.x, box.y, box.width, box.height];
  const valid =
    page !== null &&
    page !== undefined &&
    template !== null &&
    lengths.every(
      (length) => typeof length === "string" && FIXED_LENGTH.test(length),
    ) &&
    parseFloat(box.width!) > 0 &&
    parseFloat(box.height!) > 0;
  if (!valid) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }

  state.gesture += 1;
  caretInto(perform(textBoxInsertion(page, box as Box)).frame);
  return true;
}

// --------------------------------------------------------------- presence

/// The DOM point (@p container, @p offset) as a selection travels:
/// `{element, offset}`, a run and an offset into its text, or a paragraph
/// that holds none. Null outside both.
function addressOf(container: Node, offset: number): Point | null {
  const view = viewAdapter();
  if (view) {
    const point = view.sourceBoundary(view.sourcePoint(container, offset));
    if (!point) {
      return null;
    }
    container = point[0];
    offset = point[1];
  }
  const place = placeOf(container, offset, "start");
  if (place === null) {
    return null;
  }
  return place.run !== null
    ? { element: idOf(place.run), offset: place.offset }
    : { element: idOf(place.paragraph), offset: 0 };
}

/// The picture or drawing @p range covers whole, with no text beside it;
/// null for any other range.
export function frameOf(range: Range) {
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
  const frame = addressed(whole[0].getAttribute("data-odr-id"));
  return frame !== null && removableWhole(frame) ? frame : null;
}

/// Removes @p element, which the selection holds whole.
export function removeWhole(element: HTMLElement) {
  state.gesture += 1;
  if (!odr.editing.isEnabled()) {
    refuse(null, "readOnly", null);
    return false;
  }
  if (odr.editing.scope() === "paragraph") {
    refuse(null, "outOfScope", null);
    return false;
  }
  const parent = element.parentNode!;
  const index = Array.from(parent.childNodes).indexOf(element);
  const beside = placeBeside(element);
  perform(removeElement(element));
  if (beside !== null) {
    restore(beside);
  } else if (viewAdapter() && paragraphOf(parent) === null) {
    // the pages show no place outside every paragraph
    window.getSelection()!.removeAllRanges();
  } else {
    const caret = document.createRange();
    caret.setStart(parent, index);
    caret.collapse(true);
    selectSource(caret);
  }
  reportSelection(true);
  return true;
}

/// Where the caret goes once @p element, a block of a text, is gone: the
/// start of the paragraph after it, else the end of the one before. Null
/// without either, and for an element in a paragraph or on a slide.
function placeBeside(element: Element): Place | null {
  const flow = element.closest(".odr-page-body, .odr-text-flow");
  if (flow === null || paragraphOf(element.parentNode) !== null) {
    return null;
  }
  let before: HTMLElement | null = null;
  const paragraphs = flow.querySelectorAll<HTMLElement>("x-p[data-odr-id]");
  for (let i = 0; i < paragraphs.length; ++i) {
    const paragraph = paragraphs[i];
    // one in a text box or a comment is not beside the element
    if (
      element.contains(paragraph) ||
      paragraphOf(paragraph.parentNode) !== null
    ) {
      continue;
    }
    if (
      element.compareDocumentPosition(paragraph) &
      Node.DOCUMENT_POSITION_FOLLOWING
    ) {
      return { run: null, offset: 0, paragraph };
    }
    before = paragraph;
  }
  if (before === null) {
    return null;
  }
  const last = runsOf(before).pop();
  return last === undefined
    ? { run: null, offset: 0, paragraph: before }
    : { run: last, offset: last.textContent.length, paragraph: before };
}

/// Removes the table the caret is in, with the frame it is all of.
function removeTable() {
  finishComposition();
  return withView(() => {
    recordWritten();
    const table = selectedIn("table[data-odr-id]");
    if (table === null) {
      refuse(null, "range", null);
      return false;
    }
    const range = document.createRange();
    range.selectNode(table);
    return removeWhole(wholeIn(range)!);
  });
}

const IMAGE_TYPES = ["image/png", "image/jpeg", "image/gif"];
/// 10 MiB, base64-encoded, as core takes it
const IMAGE_DATA_LIMIT = Math.floor((10 * 1024 * 1024) / 3) * 4;

/// A picture of @p request `{data, type, width, height}`, `data` base64 and
/// the lengths CSS in a fixed unit: in a document of pages, on the
/// `page`-th or `gesturePage`, at `x` and `y` or in its middle; in text, at
/// the caret, in place of what it covers.
function insertPicture(request: InsertImageRequest) {
  const detail = { type: request.type === undefined ? null : request.type };
  if (!structureAllowed(detail, "picture")) {
    return false;
  }
  const valid =
    typeof request.data === "string" &&
    request.data !== "" &&
    request.data.length <= IMAGE_DATA_LIMIT &&
    IMAGE_TYPES.indexOf(request.type) !== -1 &&
    [request.width, request.height].every(
      (length) => typeof length === "string" && FIXED_LENGTH.test(length),
    ) &&
    parseFloat(request.width) > 0 &&
    parseFloat(request.height) > 0;
  if (!valid) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  const image: Picture = {
    data: request.data,
    type: request.type,
    width: request.width,
    height: request.height,
  };

  if (request.page !== undefined || pages().length > 0) {
    const page =
      request.page === undefined ? gesturePage() : pages()[request.page];
    if (page === null || page === undefined) {
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    // in the middle of the page by default
    const centred = function (side: "width" | "height") {
      const free =
        parseFloat(getComputedStyle(page)[side]) - pixels(image[side], 0);
      return centimetres(Math.max(free / 2, 0));
    };
    image.x = request.x === undefined ? centred("width") : request.x;
    image.y = request.y === undefined ? centred("height") : request.y;
    if (
      ![image.x, image.y].every(
        (length) => typeof length === "string" && FIXED_LENGTH.test(length),
      )
    ) {
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    state.gesture += 1;
    const placed = perform(placeImage(page, image));
    selectWhole(placed.element);
    return true;
  }

  const at = rangeOf({});
  if (at === null || outOfScope(at)) {
    refuse(null, at === null ? "range" : "outOfScope", at);
    return false;
  }
  state.gesture += 1;
  const caret = insertAt(at, (anchor, where) =>
    insertImage(anchor, where, image),
  );
  if (caret === null) {
    refuse(null, "range", at);
    return false;
  }
  restore(caret);
  return true;
}

/// The caret after what @p at covers. An end at the start of a later
/// paragraph, as a triple click leaves it, covers none of that one.
function caretAfter(at: Span): Span {
  let end = at.end;
  const first = runsOf(end.paragraph)[0];
  const opens =
    first === undefined ||
    (end.run === first &&
      end.offset === 0 &&
      !holdsContent(gapOf(end.paragraph, null, first)));
  const paragraphs = opens ? paragraphsAt(at) : null;
  if (paragraphs !== null && paragraphs.length > 1) {
    // no run is the paragraph's end, past a picture that closes it
    end = {
      run: null,
      offset: 0,
      paragraph: paragraphs[paragraphs.length - 2],
    };
  }
  return { start: end, end };
}

/// A comment of @p request `{text, author}` at the caret, or after what is
/// selected, dated now; text pages only.
function insertComment(request: InsertCommentRequest) {
  const detail = {};
  if (!structureAllowed(detail, "comment")) {
    return false;
  }
  const text = request.text === undefined ? "" : request.text;
  const author = request.author === undefined ? "" : request.author;
  if (
    typeof text !== "string" ||
    typeof author !== "string" ||
    // one run, as the page names it
    /[\r\n\t]/.test(text) ||
    selectedPage() !== null
  ) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  const at = rangeOf({});
  if (at === null || outOfScope(at)) {
    refuse(null, at === null ? "range" : "outOfScope", at);
    return false;
  }
  const note = {
    author,
    date: `${new Date().toISOString().slice(0, 19)}Z`,
    text,
  };
  state.gesture += 1;
  const caret = insertAt(caretAfter(at), (anchor, where) =>
    insertAnnotation(anchor, where, note),
  );
  if (caret === null) {
    refuse(null, "range", at);
    return false;
  }
  restore(caret);
  return true;
}

/// Inserts rows (@p rows) or columns, `request.count` of them (1 by
/// default), before the caret's cell or after it with `request.after`; or
/// removes the rows or columns the caret's cell spans.
export function tableGesture(
  rows: boolean,
  inserts: boolean,
  request?: InsertTableLinesRequest | null,
) {
  finishComposition();
  return withView(() => {
    recordWritten();
    request = request || {};
    const count = request.count === undefined ? 1 : request.count;
    const detail = { rows, count };
    if (!structureAllowed(detail, "table")) {
      return false;
    }
    const at = rangeOf({});
    const paragraph = at === null ? null : at.start.paragraph;
    const cell = paragraph === null ? null : paragraph.closest("td");
    const table = cell === null ? null : cell.closest("table");
    let grid =
      table === null ||
      !table.hasAttribute("data-odr-id") ||
      table.closest("[data-odr-page]") !== null
        ? null
        : tableGrid(table);
    const limit = rows ? 1000 : 63;
    if (
      grid === null ||
      typeof count !== "number" ||
      count !== Math.floor(count) ||
      count < 1 ||
      (inserts && count > limit - (rows ? grid.length : grid[0].length))
    ) {
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    let row = null as number | null;
    let column = null as number | null;
    grid.forEach((line, r) => {
      line.forEach((owner, c) => {
        if (row === null && owner.cell === cell) {
          row = r;
          column = c;
        }
      });
    });
    const start = (rows ? row : column)!;
    const span = rows ? cell!.rowSpan : cell!.colSpan;
    const step = inserts
      ? (rows ? insertRowsAt : insertColumnsAt)(
          table!,
          request.after ? start + span : start,
          count,
        )
      : deleteCellsAt(table!, rows, start, span);
    if (step === null) {
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    state.gesture += 1;
    perform(step);
    const made = step.ops[0].paragraphs;
    let landing: HTMLElement | null = null;
    if (!inserts) {
      grid = tableGrid(table!)!;
      landing =
        grid[Math.min(row!, grid.length - 1)][
          Math.min(column!, grid[0].length - 1)
        ].cell.querySelector<HTMLElement>("x-p");
    } else {
      landing =
        made.length > 0
          ? byId(made[0])
          : cell!.querySelector<HTMLElement>("x-p");
    }
    restore({ paragraph: landing!, run: null, offset: 0 });
    return true;
  });
}

/// A table of @p request `{rows, columns}` (2 by 2) at the caret, as Word
/// puts one: before the paragraph the caret opens, else before the half a
/// split there leaves after it; the caret goes into its first cell. Only
/// the body takes one.
function insertTable(request: InsertTableRequest) {
  const rows = request.rows === undefined ? 2 : request.rows;
  const columns = request.columns === undefined ? 2 : request.columns;
  const detail = { rows, columns };
  if (!structureAllowed(detail, "table")) {
    return false;
  }
  const counts = [
    [rows, 1000],
    [columns, 63],
  ];
  const at = rangeOf({});
  const paragraph = at === null ? null : at.start.paragraph;
  if (
    !counts.every(
      (count) =>
        typeof count[0] === "number" &&
        count[0] === Math.floor(count[0]) &&
        count[0] >= 1 &&
        count[0] <= count[1],
    ) ||
    paragraph === null ||
    listOf(paragraph) !== null ||
    paragraph.closest("td, [data-odr-page], .odr-text-frame") !== null
  ) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  state.gesture += 1;
  const runs = runsOf(paragraph);
  const opens =
    isCollapsed(at!) &&
    (at!.start.run === null
      ? leadsNothing(paragraph)
      : at!.start.run === runs[0] && at!.start.offset === 0);
  let before = opens ? paragraph : null;
  if (before === null) {
    const split = splitAt(at!);
    if (split === null) {
      refuse(null, "range", at);
      return false;
    }
    before = split.paragraph;
  }
  const made = perform(insertTableBefore(before, rows, columns));
  restore({
    paragraph: made.element.querySelector<HTMLElement>("x-p")!,
    run: null,
    offset: 0,
  });
  return true;
}

/// The local selection in the text, or a frame, null for neither.
function selectionInText(
  selection: Selection,
): TextSelection | FrameSelection | null {
  if (!selection.isCollapsed) {
    const view = viewAdapter();
    const range = view
      ? view.inputRange(selection.getRangeAt(0))
      : selection.getRangeAt(0);
    const frame = range ? wholeIn(range) : null;
    if (frame !== null) {
      return { frame: idOf(frame) };
    }
  }
  const anchor = addressOf(selection.anchorNode!, selection.anchorOffset);
  const focus = addressOf(selection.focusNode!, selection.focusOffset);
  return anchor === null || focus === null
    ? null
    : { ranges: [{ anchor, focus }] };
}

/// The local selection as `collaborative-editing.md` presence item 2
/// addresses it, with the slide it is on; null where it is in neither text
/// nor a slide.
function presence(): EditSelection | null {
  const selection = window.getSelection();
  if (selection === null || selection.anchorNode === null) {
    return null;
  }
  const found = selectionInText(selection);
  const page = selectedPage();
  if (page === null) {
    return found;
  }
  return Object.assign({ slide: pageIdOf(page) }, found);
}

/// The model's DOM point @p position names, null where the page lacks its
/// element. A paragraph stands for the start of its first run.
function pointOf(position: Point): Boundary | null {
  let element = addressed(position.element);
  if (element === null) {
    return null;
  }
  let offset = position.offset;
  if (element.tagName === "X-P") {
    const first = runsOf(element)[0];
    if (first === undefined) {
      return [element, 0];
    }
    element = first;
    offset = 0;
  }
  const walker = document.createTreeWalker(element, NodeFilter.SHOW_TEXT);
  let last: Text | null = null;
  while (walker.nextNode()) {
    const node = walker.currentNode as Text;
    if (offset <= node.data.length) {
      return [node, offset];
    }
    offset -= node.data.length;
    last = node;
  }
  return last === null ? [element, 0] : [last, last.data.length];
}

/// Where @p position shows: in the pages a view projects, or the model.
function shownPoint(position: Point) {
  const point = pointOf(position);
  const view = viewAdapter();
  if (point === null || !view) {
    return point;
  }
  const node =
    point[0].nodeType === 1 ? (point[0] as Element) : point[0].parentElement!;
  const owner = node.closest("x-s[data-odr-id], x-p[data-odr-id]")!;
  return view.viewPoint({
    element: owner,
    offset: view.offsetIn(owner, point[0], point[1]),
  });
}

function collapsedAt(point: Boundary) {
  const range = document.createRange();
  range.setStart(point[0], point[1]);
  return range;
}

/// What shows @p id: in the pages a view projects, every piece of it.
function shownElements(id: ElementId) {
  if (!viewAdapter()) {
    const element = addressed(id);
    return element === null ? [] : [element];
  }
  return Array.from(
    document.querySelectorAll(`[data-odr-source-id="${String(id)}"]`),
  );
}

/// The ranges, caret and outlined boxes @p selection shows now, for
/// `odr.highlight`.
function shownSelection(selection: Partial<SlideSelection>): ShownSelection {
  const ranges: Range[] = [];
  let caret: Range | null = null;
  if (selection.frame !== undefined) {
    const shown = shownElements(selection.frame);
    return {
      ranges,
      caret,
      boxes: shown,
      target: shown[0] || addressed(selection.frame),
    };
  }
  if (selection.ranges === undefined) {
    // on a slide, but in none of its text
    const slide = document.querySelector(
      `[data-odr-page="${String(selection.slide)}"]`,
    );
    return {
      ranges,
      caret,
      boxes: slide === null ? [] : [slide],
      target: slide,
    };
  }
  selection.ranges.forEach((range) => {
    const anchor = shownPoint(range.anchor);
    const focus = shownPoint(range.focus);
    if (anchor === null || focus === null) {
      return;
    }
    caret = collapsedAt(focus);
    const tinted = collapsedAt(anchor);
    if (tinted.comparePoint(focus[0], focus[1]) < 0) {
      tinted.setStart(focus[0], focus[1]);
      tinted.setEnd(anchor[0], anchor[1]);
    } else {
      tinted.setEnd(focus[0], focus[1]);
    }
    if (!tinted.collapsed) {
      ranges.push(tinted);
    }
  });
  const last = selection.ranges[selection.ranges.length - 1];
  const at = last === undefined ? null : pointOf(last.focus);
  if (caret === null && at !== null && viewAdapter()) {
    // a view lays its pages out from the start, so what it has not is below
    return { ranges, caret, away: "bottom" };
  }
  const target =
    at === null
      ? null
      : at[0].nodeType === 1
        ? (at[0] as Element)
        : at[0].parentElement;
  return { ranges, caret, target };
}

/// Whether position @p pair[0] comes before @p pair[1] in the text.
function precedes(pair: [Point, Point]) {
  const first = pointOf(pair[0]);
  const second = pointOf(pair[1]);
  return (
    first !== null &&
    second !== null &&
    collapsedAt(first).comparePoint(second[0], second[1]) >= 0
  );
}

function start() {
  // A view with no addressed page, paragraph or run is not this editor's: a
  // sheet's editing is an overlay, and its cells state no id. A new document
  // has one empty paragraph and no run, and a new drawing only its page.
  if (
    document.querySelector(
      ".odr-pages > [data-odr-page], x-p[data-odr-id], x-s[data-odr-id], " +
        "template.odr-text-box-template",
    ) === null
  ) {
    return;
  }

  listenToFormat();
  listenToInput();
  odr.editing.attach({
    enable() {
      root.setAttribute("contenteditable", "true");
      markFrames();
      markActiveFrame();
    },
    disable() {
      finishComposition();
      dropPending();
      root.removeAttribute("contenteditable");
      markActiveFrame();
      markSelectedFrame();
    },
    operations,
    connect(id: number) {
      state.client = id;
      sent.clear();
      if (undone.length > 0) {
        undone.length = 0;
        // a host shows whether there is a redo
        odr.editing.changed();
      }
    },
    applyRemote,
    presence,
    precedes,
    resolveSelection: shownSelection as (
      selection: EditSelection,
    ) => ShownSelection,
    /// Records what an open composition wrote, so it is a step of its own
    /// before the page takes an answer or another participant's edit.
    settle() {
      finishComposition();
      recordWritten();
    },
    disconnect() {
      sent.clear();
    },
    acknowledged: sent.acknowledged,
    rebase: sent.rebase,
    rollback(transactions) {
      dropPending();
      const taken = sent.rollback(transactions);
      markFrames();
      return taken;
    },
    formats() {
      return (properties as FormatKey[])
        .concat(paragraphKeys)
        .filter((key) => offers("data-odr-formats", key));
    },
    shiftIndent,
    strokes: {
      offered() {
        return (
          odr.editing.scope() !== "paragraph" &&
          offers("data-odr-inserts", "stroke") &&
          (pages().length > 0 || textRoot() !== null)
        );
      },
      ready(detail) {
        if (!structureAllowed(detail, "stroke")) {
          return false;
        }
        if (pages().length === 0 && textRoot() === null) {
          odr.editing.refuse("unsupportedEdit", detail);
          return false;
        }
        finishComposition();
        return true;
      },
      layerAt(event) {
        const text = textRoot();
        if (text !== null) {
          const shown = viewAdapter()
            ? (event.target as Element).closest(".odr-pagination-page")
            : text;
          return shown === null || !text.contains(event.target as Element)
            ? null
            : odr.editing.getTool() === "eraser"
              ? (shown as HTMLElement)
              : nearestParagraph(shown, event);
        }
        const page = (event.target as Element).closest<HTMLElement>(
          "[data-odr-page]",
        );
        return pages().indexOf(page!) === -1 ? null : page;
      },
      insert(layer, stroke) {
        const model = modelOf(layer);
        // another participant may have taken it meanwhile
        if (model === null || !model.isConnected) {
          return;
        }
        state.gesture += 1;
        perform(insertStroke(model, stroke));
      },
      erase(frames) {
        state.gesture += 1;
        // one after the other, or an undo would put one ahead of a neighbour
        // still gone; the view may show others after the first
        withView(() => {
          frames.map(modelOf).forEach((frame) => {
            perform(removeElement(frame!));
          });
        });
      },
    },
    supports(gesture) {
      if (gesture === "shiftIndent") {
        return (
          offers("data-odr-formats", "indent") ||
          offers("data-odr-formats", "level")
        );
      }
      const needs = (
        {
          insertTextBox: "template.odr-text-box-template",
          insertSlide: "template.odr-slide-template",
          removeSlide: "template.odr-slide-template",
          moveSlide: "template.odr-slide-template",
        } as Partial<Record<EditGesture, string>>
      )[gesture];
      // what `data-odr-inserts` names it, null where every file takes it
      const inserts = (
        {
          insertTable: "table",
          insertTableRow: "table",
          removeTableRow: "table",
          insertTableColumn: "table",
          removeTableColumn: "table",
          insertComment: "comment",
          insertImage: "picture",
          removeTable: null,
        } as Partial<Record<EditGesture, string | null>>
      )[gesture];
      if (needs === undefined && inserts === undefined) {
        return true;
      }
      if (odr.editing.scope() === "paragraph") {
        return false;
      }
      if (needs !== undefined) {
        return document.querySelector(needs) !== null;
      }
      // of these, a slide takes a picture only
      return (
        inserts === null ||
        (offers("data-odr-inserts", inserts!) &&
          (inserts === "picture" || pages().length === 0))
      );
    },
    insertSlide,
    insertTextBox,
    removeSlide,
    moveSlide,
    currentSlide,
    removeTable,
    insertTable(request) {
      finishComposition();
      return withView(() => {
        recordWritten();
        return insertTable(request || {});
      });
    },
    insertTableRow(request) {
      return tableGesture(true, true, request);
    },
    removeTableRow() {
      return tableGesture(true, false, {});
    },
    insertTableColumn(request) {
      return tableGesture(false, true, request);
    },
    removeTableColumn() {
      return tableGesture(false, false, {});
    },
    insertImage(request) {
      finishComposition();
      return withView(() => {
        recordWritten();
        return insertPicture(request || {});
      });
    },
    insertComment(request) {
      finishComposition();
      return withView(() => {
        recordWritten();
        return insertComment(request || {});
      });
    },
    format(style) {
      finishComposition();
      return withView(() => {
        recordWritten();
        return format(style, rangeOf({}));
      });
    },
    toggle(property) {
      finishComposition();
      return withView(() => {
        recordWritten();
        return toggle(property, rangeOf({}));
      });
    },
    canUndo() {
      return done.length > 0;
    },
    canRedo() {
      return undone.length > 0;
    },
    undo() {
      finishComposition();
      return withView(() => {
        recordWritten();
        if (done.length === 0) {
          return false;
        }
        const taken = done[done.length - 1].gesture;
        const steps: Step[] = [];
        for (
          let at = done.length - 1;
          at >= 0 && done[at].gesture === taken;
          --at
        ) {
          steps.unshift(done[at]);
        }
        const inverse = odr.editing.isConnected() ? inverseOf(steps) : [];
        if (inverse === null) {
          odr.editing.refuse("unsupportedEdit", null);
          return false;
        }
        let step!: Step;
        while (done.length > 0 && done[done.length - 1].gesture === taken) {
          step = done.pop()!;
          takeBack(step);
          undone.push(step);
        }
        sent.remember(odr.editing.submit(inverse), inverse, () => {
          for (let i = 0; i < steps.length; ++i) {
            applyAgain(steps[i]);
            undone.splice(undone.lastIndexOf(steps[i]), 1);
            done.push(steps[i]);
          }
        });
        const view: SelectionView = viewAdapter() || plainView;
        if (step.caretBefore !== undefined) {
          restore(step.caretBefore);
        } else {
          view.restore(step.selectionBefore);
        }
        odr.editing.changed();
        markFrames();
        return true;
      });
    },
    redo() {
      finishComposition();
      return withView(() => {
        recordWritten();
        if (undone.length === 0) {
          return false;
        }
        const given = undone[undone.length - 1].gesture;
        const steps: Step[] = [];
        let at = undone.length - 1;
        for (; at >= 0 && undone[at].gesture === given; --at) {
          steps.push(undone[at]);
        }
        const again = odr.editing.isConnected() ? redoOf(steps) : [];
        if (again === null) {
          odr.editing.refuse("unsupportedEdit", null);
          return false;
        }
        let step!: Step;
        while (
          undone.length > 0 &&
          undone[undone.length - 1].gesture === given
        ) {
          step = undone.pop()!;
          applyAgain(step);
          done.push(step);
        }
        sent.remember(odr.editing.submit(again), again, () => {
          for (let i = steps.length - 1; i >= 0; --i) {
            takeBack(steps[i]);
            done.splice(done.lastIndexOf(steps[i]), 1);
            undone.push(steps[i]);
          }
        });
        ((viewAdapter() || plainView) as SelectionView).restore(
          step.selectionAfter,
        );
        odr.editing.changed();
        markFrames();
        return true;
      });
    },
    committed() {
      finishComposition();
      dropPending();
      done.length = 0;
      undone.length = 0;
    },
  });
}

start();
