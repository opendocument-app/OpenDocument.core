// The steps an edit is made of. A builder answers `{ops, apply, revert}`: what
// goes on the wire, and the two halves of doing it and taking it back.

import { odr } from "../odr.ts";
import type { Op, Stroke } from "../odr.ts";
import type {
  Alignment,
  ElementId,
  FormatStyle,
  SelectionStyle,
} from "../../page-api";
import {
  root,
  viewAdapter,
  mint,
  idOf,
  pageIdOf,
  MARKER,
  takesNoRoom,
  paragraphOf,
  isLineBox,
  lineBoxOf,
  refreshLineBox,
  shellCopy,
  isListBox,
  paragraphAfter,
  addressed,
  putBack,
  hexOf,
  indentOf,
  pixels,
  centimetres,
  pages,
} from "./model.ts";
import type { StepSelection } from "./model.ts";
import type { Place } from "./caret.ts";
import { renumber, splitItem } from "./lists.ts";
import { sent } from "./session.ts";

export interface Step {
  ops: Op[];
  apply(): void;
  revert(): void;
  /// The gesture it is part of. The log sets it.
  gesture?: number;
  selectionBefore?: StepSelection | null;
  selectionAfter?: StepSelection | null;
  /// Where undo puts the caret instead of `selectionBefore`.
  caretBefore?: Place;
}

export interface RunStep extends Step {
  run: HTMLElement;
}

export interface ParagraphStep extends Step {
  paragraph: HTMLElement;
}

export interface ElementStep extends Step {
  element: HTMLElement;
}

export interface SplitStep extends Step {
  /// The paragraph the split made, null while it is not applied.
  readonly tail: HTMLElement | null;
}

export interface SlideStep extends Step {
  slide: HTMLElement;
}

export interface FrameStep extends Step {
  frame: HTMLElement;
}

export type Undo = () => void;

/// The side of its anchor an insert goes to; `"parent"` puts it last in that.
export type Side = "before" | "after";
export type Where = Side | "parent";

/// Where a node sat.
export interface NodePlace {
  node: Node;
  parent: Node;
  next: Node | null;
}

/// Where an element sat when the page took it away.
export interface RemovedFrom {
  parent: Node;
  next: (Node & { odrRemovedFrom?: RemovedFrom }) | null;
  /// See `styledLineOf`.
  styled: Element | null;
  /// Of a paragraph a merge took: what went over, the items and lists that
  /// left empty, and what takes `rejoin` back.
  moved?: Node[];
  holders?: Removable[];
  rejoined?: Undo;
}

/// An element the page may take away.
export interface Removable extends HTMLElement {
  odrRemovedFrom?: RemovedFrom;
}

/// What the run of a text op held.
export interface TextChange {
  before: string;
  after: string;
}

export type TextKey =
  | "bold"
  | "italic"
  | "underline"
  | "strikethrough"
  | "highlight"
  | "color"
  | "size"
  | "font"
  | "position";

/// The `style` of a `setTextStyle`.
export type TextStyle = Pick<FormatStyle, TextKey>;

/// The style a run shows.
export type ShownTextStyle = Required<Pick<SelectionStyle, TextKey>>;

/// The `style` of a `setParagraphStyle`.
export interface ParagraphStyle {
  align?: Alignment;
  indent?: string | null;
  firstLine?: string | null;
}

export type BoxKey = "x" | "y" | "width" | "height";

/// The place and size of a frame, as CSS lengths.
export type Box = Record<BoxKey, string>;

/// A picture file, `data` in base64, and its size as CSS lengths.
export interface Picture {
  data: string;
  type: string;
  width: string;
  height: string;
  /// Its place on a page.
  x?: string;
  y?: string;
}

/// What a comment holds.
export interface Note {
  author?: string;
  date?: string;
  text?: string;
  /// The ids of its paragraph and run, where another participant named them.
  paragraph?: ElementId;
  run?: ElementId;
}

/// A clone of a template: the created ids by the attribute that lists them,
/// and the elements by id.
interface Instance {
  fragment: DocumentFragment;
  ids: Record<string, ElementId[]>;
  elements: Record<string, HTMLElement>;
}

/// Copies `key` of @p from to @p to.
export function copyKey<T, K extends keyof T>(to: T, from: T, key: K) {
  to[key] = from[key];
}

// the run a merge's paragraph ended with, which its inverse splits after
export const merges = new WeakMap<Op, ElementId | null>();
// `setListStart`s that make a list continue another, whose style it takes
// and which it may join; as in the core, no op takes that back
export const continuations = new WeakSet<Op>();

// what the page took away, by id: a restore puts that back, not a copy
export const removed = new Map<string, Removable>();

/// The element @p id names in the model, or in what the page took away: the
/// session may have ordered an edit there first. Throws where there is none.
export function byId(id: ElementId) {
  let found = addressed(id);
  removed.forEach((element) => {
    // what a merge left of a paragraph holds nothing the session knows
    if (found === null && element.odrRemovedFrom!.moved === undefined) {
      found =
        element.getAttribute("data-odr-id") === String(id)
          ? element
          : element.querySelector<HTMLElement>(`[data-odr-id="${String(id)}"]`);
    }
  });
  if (found === null) {
    throw new Error(`no element ${id}`);
  }
  return found;
}

// what a text op's run held before and after the step that made it, by op
export const texts = new WeakMap<Op, TextChange>();

/// The `deleteText` and `insertText` that turn @p before into @p after in
/// run @p id.
export function textOps(id: ElementId, before: string, after: string) {
  const ops: Op[] = [];
  const difference = odr.editing.textDifference(before, after);
  const offset = difference.offset;
  if (difference.deleted !== "") {
    ops.push({
      op: "deleteText",
      id,
      offset,
      text: difference.deleted,
    });
  }
  if (difference.inserted !== "") {
    ops.push({
      op: "insertText",
      id,
      offset,
      text: difference.inserted,
    });
  }
  ops.forEach((op) => {
    texts.set(op, { before, after });
  });
  return ops;
}

export function setRunText(run: HTMLElement, text: string): Step | null {
  const before = run.textContent;
  if (text === before) {
    return null; // an edit that changes nothing is not an operation
  }
  return {
    ops: textOps(idOf(run), before, text),
    apply() {
      run.textContent = text;
    },
    revert() {
      run.textContent = before;
    },
  };
}

/// A run beside @p anchor, cloned from it so it lands in the same parent -
/// which is what gives it the same style on replay.
/// @p given is the id another participant created it under; else a fresh
/// one. The same holds for every builder that creates.
export function insertRun(
  anchor: HTMLElement,
  where: Side,
  text: string,
  given?: ElementId,
): RunStep {
  const id = given === undefined ? mint() : given;
  const run = shellCopy(anchor, id);
  run.textContent = text;
  const op: Op = { op: "insertRun", text, id };
  op[where] = idOf(anchor);
  return {
    run,
    ops: [op],
    apply() {
      anchor.parentNode!.insertBefore(
        run,
        where === "after" ? anchor.nextSibling : anchor,
      );
    },
    revert() {
      run.parentNode!.removeChild(run);
    },
  };
}

/// The first run of a paragraph that holds none: what a reader types into
/// after Enter.
export function appendRun(
  paragraph: HTMLElement,
  text: string,
  given?: ElementId,
): RunStep {
  const id = given === undefined ? mint() : given;
  const run = document.createElement("x-s");
  run.setAttribute("data-odr-id", String(id));
  run.textContent = text;
  return {
    run,
    ops: [{ op: "insertRun", parent: idOf(paragraph), text, id }],
    apply() {
      // ahead of the line box, which is the paragraph's last child
      paragraph.insertBefore(run, paragraph.lastChild);
      refreshLineBox(paragraph);
    },
    revert() {
      paragraph.removeChild(run);
      refreshLineBox(paragraph);
    },
  };
}

/// A line break beside the run @p anchor, or last in the paragraph
/// @p anchor where @p where is `"parent"`. The empty `x-s` after the `<br>`
/// is what the renderer writes for the style of the line it opens.
export function insertLineBreak(
  anchor: HTMLElement,
  where: Where,
  given?: ElementId,
): ElementStep {
  const id = given === undefined ? mint() : given;
  const lineBreak = document.createElement("br");
  lineBreak.setAttribute("data-odr-id", String(id));
  const styled = document.createElement("x-s");
  if (where !== "parent" && anchor.hasAttribute("style")) {
    styled.setAttribute("style", anchor.getAttribute("style")!);
  }
  const paragraph = where === "parent" ? anchor : paragraphOf(anchor)!;
  const op: Op = { op: "insertLineBreak", id };
  op[where] = idOf(anchor);
  return {
    element: lineBreak,
    ops: [op],
    apply() {
      const parent = where === "parent" ? anchor : anchor.parentNode!;
      const before =
        where === "parent"
          ? lineBoxOf(anchor)
          : where === "after"
            ? anchor.nextSibling
            : anchor;
      parent.insertBefore(lineBreak, before);
      parent.insertBefore(styled, before);
      refreshLineBox(paragraph);
    },
    revert() {
      lineBreak.parentNode!.removeChild(lineBreak);
      styled.parentNode!.removeChild(styled);
      refreshLineBox(paragraph);
    },
  };
}

/// The frame the renderer draws around a picture of @p image, placed by
/// @p style, the `img` filling it.
function pictureFrame(image: Picture, id: ElementId, style: string) {
  const frame = document.createElement("div");
  frame.setAttribute(
    "style",
    `${style}width:${image.width};height:${image.height};`,
  );
  frame.setAttribute("data-odr-id", String(id));
  const picture = document.createElement("img");
  picture.setAttribute(
    "style",
    "position:absolute;left:0;top:0;width:100%;height:100%",
  );
  picture.setAttribute("alt", "");
  picture.setAttribute("src", `data:${image.type};base64,${image.data}`);
  frame.appendChild(picture);
  return frame;
}

/// The `insertImage` op of @p image, yet to be placed.
function imageOp(image: Picture, id: ElementId): Op {
  return {
    op: "insertImage",
    id,
    data: image.data,
    type: image.type,
    width: image.width,
    height: image.height,
  };
}

/// A picture of @p image (`{data, type, width, height}`) as a character,
/// placed as `insertLineBreak` places a line break.
export function insertImage(
  anchor: HTMLElement,
  where: Where,
  image: Picture,
  given?: ElementId,
): ElementStep {
  const id = given === undefined ? mint() : given;
  const frame = pictureFrame(
    image,
    id,
    "position:relative;display:inline-block;",
  );
  const paragraph = where === "parent" ? anchor : paragraphOf(anchor)!;
  const op = imageOp(image, id);
  op[where] = idOf(anchor);
  return {
    element: frame,
    ops: [op],
    apply() {
      const parent = where === "parent" ? anchor : anchor.parentNode!;
      const before =
        where === "parent"
          ? lineBoxOf(anchor)
          : where === "after"
            ? anchor.nextSibling
            : anchor;
      parent.insertBefore(frame, before);
      refreshLineBox(paragraph);
    },
    revert() {
      frame.parentNode!.removeChild(frame);
      refreshLineBox(paragraph);
    },
  };
}

/// A comment of @p note (`{author, date, text}`), placed as
/// `insertLineBreak` places a line break; marked up as the render marks one.
export function insertAnnotation(
  anchor: HTMLElement,
  where: Where,
  note: Note,
  given?: ElementId,
): ElementStep {
  const id = given === undefined ? mint() : given;
  const marker = document.createElement("x-annotation");
  marker.setAttribute("tabindex", "0");
  marker.setAttribute("contenteditable", "false");
  marker.setAttribute("aria-label", "comment");
  marker.setAttribute("data-odr-id", String(id));
  const aside = marker.appendChild(document.createElement("aside"));
  aside.setAttribute("contenteditable", "true");
  const date = /^\d{4}-\d\d-\d\dT\d\d:\d\d/.test(note.date || "")
    ? `${note.date!.slice(0, 10)} ${note.date!.slice(11, 16)}`
    : note.date || "";
  const head = [note.author || "", date].filter(Boolean).join(", ");
  if (head !== "") {
    const line = aside.appendChild(document.createElement("div"));
    line.className = "odr-annotation-head";
    line.setAttribute("contenteditable", "false");
    line.textContent = head;
  }
  // a local one names its paragraph and run, so its text edits at once;
  // another participant's has the names its op gave, if any
  const named = function (name: ElementId | undefined) {
    return name !== undefined ? name : given === undefined ? mint() : null;
  };
  const text = aside.appendChild(document.createElement("x-p"));
  text.style.display = "block";
  const paragraphId = named(note.paragraph);
  if (paragraphId !== null) {
    text.setAttribute("data-odr-id", String(paragraphId));
  }
  let runId: ElementId | null = null;
  if (note.text) {
    runId = named(note.run);
    const run = text.appendChild(document.createElement("x-s"));
    if (runId !== null) {
      run.setAttribute("data-odr-id", String(runId));
    }
    run.textContent = note.text;
  }
  text.appendChild(document.createElement(note.text ? "wbr" : "br"));

  const paragraph = where === "parent" ? anchor : paragraphOf(anchor)!;
  const op: Op = {
    op: "insertAnnotation",
    id,
    author: note.author || "",
    date: note.date || "",
    text: note.text || "",
  };
  if (paragraphId !== null) {
    op.paragraph = paragraphId;
  }
  if (runId !== null) {
    op.run = runId;
  }
  op[where] = idOf(anchor);
  return {
    element: marker,
    ops: [op],
    apply() {
      const parent = where === "parent" ? anchor : anchor.parentNode!;
      const before =
        where === "parent"
          ? lineBoxOf(anchor)
          : where === "after"
            ? anchor.nextSibling
            : anchor;
      parent.insertBefore(marker, before);
      refreshLineBox(paragraph);
    },
    revert() {
      marker.parentNode!.removeChild(marker);
      refreshLineBox(paragraph);
    },
  };
}

/// A picture of @p image on the slide or drawing page @p page, at
/// `image.x` and `image.y`.
export function placeImage(
  page: HTMLElement,
  image: Picture,
  given?: ElementId,
): ElementStep {
  const id = given === undefined ? mint() : given;
  const frame = pictureFrame(
    image,
    id,
    `display:block;position:absolute;left:${image.x};top:${image.y};`,
  );
  const op = imageOp(image, id);
  op.page = pageIdOf(page);
  op.x = image.x;
  op.y = image.y;
  return {
    element: frame,
    ops: [op],
    apply() {
      page.insertBefore(frame, given === undefined ? null : unordered(page));
    },
    revert() {
      page.removeChild(frame);
    },
  };
}

/// The first child of @p layer that waits for the session's answer: what
/// another participant put there lies under it. Null for none.
function unordered(layer: Element) {
  return (
    Array.from(layer.children).find((child) =>
      sent.inserted(child.getAttribute("data-odr-id")),
    ) || null
  );
}

/// @p stroke, as `strokeFrame` takes it, on @p layer: a page, or a paragraph,
/// ahead of whose text it then stands as in the file.
export function insertStroke(
  layer: HTMLElement,
  stroke: Stroke,
  given?: ElementId,
): ElementStep {
  const onPage = layer.hasAttribute("data-odr-page");
  const id = given === undefined ? mint() : given;
  const op: Op = {
    op: "insertStroke",
    id,
    points: stroke.points,
    color: stroke.color,
    width: stroke.width,
  };
  if (onPage) {
    op.page = pageIdOf(layer);
  } else {
    op.paragraph = idOf(layer);
  }
  const frame = odr.editing.strokeFrame(stroke);
  frame.setAttribute("data-odr-id", String(id));
  return {
    element: frame,
    ops: [op],
    apply() {
      const own = given === undefined ? null : unordered(layer);
      let next: Node | null = onPage ? own : layer.firstChild;
      // past the lines drawn before, to lie over them
      while (
        !onPage &&
        next !== own &&
        next !== null &&
        next.nodeType === 1 &&
        ((next as Element).matches(MARKER) || takesNoRoom(next))
      ) {
        next = next.nextSibling;
      }
      layer.insertBefore(frame, next);
    },
    revert() {
      frame.remove();
    },
  };
}

/// The empty, unaddressed `x-s` the renderer writes after line break
/// @p element, or null.
export function styledLineOf(element: Element) {
  const next = element.nextSibling as Element | null;
  return element.nodeName === "BR" &&
    next !== null &&
    next.nodeName === "X-S" &&
    !next.hasAttribute("data-odr-id") &&
    next.firstChild === null
    ? next
    : null;
}

export function removeElement(element: HTMLElement): Step {
  const parent = element.parentNode!;
  const styled = styledLineOf(element);
  const at = styled === null ? element.nextSibling : styled.nextSibling;
  const paragraph = element.nodeName === "BR" ? paragraphOf(element) : null;
  return {
    ops: [{ op: "removeElement", id: idOf(element) }],
    apply() {
      leaving(element);
      removed.set(String(idOf(element)), element);
      parent.removeChild(element);
      if (styled !== null) {
        parent.removeChild(styled);
      }
      if (paragraph !== null) {
        refreshLineBox(paragraph);
      }
    },
    revert() {
      removed.delete(String(idOf(element)));
      putBack(parent, element, at);
      if (styled !== null) {
        parent.insertBefore(styled, element.nextSibling);
      }
      if (paragraph !== null) {
        refreshLineBox(paragraph);
      }
    },
  };
}

/// Notes where @p element sits, for a restore the session sends.
export function leaving(element: Removable) {
  const styled = styledLineOf(element);
  element.odrRemovedFrom = {
    parent: element.parentNode!,
    next: pastBlanks((styled || element).nextSibling),
    styled,
  };
}

/// Puts @p element back where it left, as the core does: ahead of what
/// followed it, wherever that went meanwhile. Throws where that is gone.
export function putReturning(element: Removable) {
  let from = element.odrRemovedFrom!;
  while (
    from.next !== null &&
    from.next.parentNode === null &&
    from.next.odrRemovedFrom !== undefined
  ) {
    from = from.next.odrRemovedFrom;
  }
  const next = from.next;
  if (next !== null && next.parentNode === null && !isLineBox(next)) {
    throw new Error("what followed the element is gone");
  }
  const parent = next === null ? null : next.parentNode;
  putBack(parent === null ? from.parent : parent, element, next);
}

/// @p node or the first after it that is no space between elements, which
/// stays where it is as an edit moves those.
function pastBlanks(node: Node | null) {
  while (
    node !== null &&
    node.nodeType === 3 &&
    !/\S/.test((node as Text).data)
  ) {
    node = node.nextSibling;
  }
  return node;
}

/// Whether something other than the line box follows @p node.
function followedByContent(node: Node) {
  for (let next = node.nextSibling; next !== null; next = next.nextSibling) {
    if (!isLineBox(next)) {
      return true;
    }
  }
  return false;
}

/// Splits @p element after @p stays - one of its children, or null to move
/// all of them - into a copy of itself, the one in @p copies on a redo, as
/// later steps hold it. The line box is the paragraph's own and stays out of
/// the move.
function splitLevel(
  element: HTMLElement,
  stays: Node | null,
  id: ElementId | null,
  undoLog: Undo[],
  copies: Map<HTMLElement, HTMLElement>,
) {
  const copy = copies.get(element) || shellCopy(element, id);
  copies.set(element, copy);
  element.parentNode!.insertBefore(copy, element.nextSibling);
  undoLog.push(() => {
    copy.textContent = "";
    copy.parentNode!.removeChild(copy);
  });

  // What moved, in order, rather than a sibling captured per node: the one
  // after the last of them is the line box, which `refreshLineBox` replaces.
  const moved: Node[] = [];
  let node = stays === null ? element.firstChild : stays.nextSibling;
  while (node !== null) {
    const next = node.nextSibling;
    if (
      !isLineBox(node) &&
      !((node as Element).matches && (node as Element).matches(MARKER))
    ) {
      moved.push(node);
      copy.appendChild(node);
    }
    node = next;
  }
  undoLog.push(() => {
    const box = lineBoxOf(element);
    for (let i = 0; i < moved.length; ++i) {
      element.insertBefore(moved[i], box);
    }
  });
  return copy;
}

/// No `after` splits before every child, stated as an absent key.
function splitOp(paragraph: Element, after: Element | null, id: ElementId) {
  const op: Op = { op: "splitParagraph", paragraph: idOf(paragraph), id };
  if (after !== null) {
    op.after = idOf(after);
  }
  return op;
}

/// Splits @p paragraph after @p after - one of its runs, or null to move
/// everything. Every span and link on the way up is split too.
export function splitParagraph(
  paragraph: HTMLElement,
  after: HTMLElement | null,
  given?: ElementId,
): SplitStep {
  const id = given === undefined ? mint() : given;
  let undoLog: Undo[] = [];
  const copies = new Map<HTMLElement, HTMLElement>();
  let tail: HTMLElement | null = null;

  return {
    get tail() {
      return tail;
    },
    ops: [splitOp(paragraph, after, id)],
    apply() {
      undoLog = [];
      let stays: Node | null = after;
      let level =
        after === null ? paragraph : (after.parentNode as HTMLElement);
      while (level !== paragraph) {
        // as the core does: a wrapper with nothing after the cut stays whole
        if (followedByContent(stays!)) {
          splitLevel(level, stays, null, undoLog, copies);
        }
        stays = level;
        level = level.parentNode as HTMLElement;
      }
      tail = splitLevel(paragraph, stays, id, undoLog, copies);
      const unsplit = splitItem(paragraph, tail);
      if (unsplit !== null) {
        undoLog.push(unsplit);
      }
      refreshLineBox(paragraph);
      refreshLineBox(tail);
    },
    revert() {
      for (let i = undoLog.length - 1; i >= 0; --i) {
        undoLog[i]();
      }
      undoLog = [];
      refreshLineBox(paragraph);
      tail = null;
    },
  };
}

/// Moves the places of what was taken from the end of @p paragraph and of
/// @p next as a merge joins them, @p moved what goes over. Answers what takes
/// that back.
function rejoin(paragraph: Element, next: Element, moved: Node[]): Undo {
  const changes: { element: Removable; from: RemovedFrom; now: RemovedFrom }[] =
    [];
  removed.forEach((element) => {
    const from = element.odrRemovedFrom!;
    const last = from.next === null || isLineBox(from.next);
    const first = from.parent === paragraph;
    if (!last || !(first ? moved.length > 0 : from.parent === next)) {
      return;
    }
    const now = Object.assign({}, from, {
      parent: paragraph,
      next: first ? moved[0] : null,
    });
    element.odrRemovedFrom = now;
    changes.push({ element, from, now });
  });
  return function () {
    changes.forEach((change) => {
      if (change.element.odrRemovedFrom === change.now) {
        change.element.odrRemovedFrom = change.from;
      }
    });
  };
}

/// Splits @p paragraph after @p after, or before all of it where that is
/// null, into @p back: the paragraph a merge took returns where it was, with
/// the lists that left empty.
export function unmergeParagraph(
  paragraph: HTMLElement,
  after: HTMLElement | null,
  back: Removable,
): Step {
  const from = back.odrRemovedFrom!;
  let undoLog: Undo[] = [];

  /// @p stays, or the last after it that no op names and the merge did not
  /// bring: what is left of @p paragraph there.
  function pastOwn(level: Element, stays: Node | null) {
    let node = stays === null ? level.firstChild : stays.nextSibling;
    while (
      node !== null &&
      !isLineBox(node) &&
      from.moved!.indexOf(node) === -1 &&
      !(
        node.nodeType === 1 &&
        ((node as Element).hasAttribute("data-odr-id") ||
          (node as Element).querySelector("[data-odr-id]") !== null)
      )
    ) {
      stays = node;
      node = node.nextSibling;
    }
    return stays;
  }

  function revert() {
    for (let i = undoLog.length - 1; i >= 0; --i) {
      undoLog[i]();
    }
    undoLog = [];
    removed.set(String(idOf(back)), back);
    refreshLineBox(paragraph);
    renumber();
  }

  function putHeld(element: Removable) {
    putReturning(element);
    undoLog.push(() => {
      element.parentNode!.removeChild(element);
    });
  }

  return {
    ops: [],
    apply() {
      if (from.moved === undefined) {
        throw new Error("no merge took that paragraph");
      }
      let stays: Node | null = after;
      let level =
        after === null ? paragraph : (after.parentNode as HTMLElement);
      while (level !== paragraph) {
        stays = pastOwn(level, stays);
        if (followedByContent(stays!)) {
          splitLevel(level, stays, null, undoLog, new Map());
        }
        stays = level;
        level = level.parentNode as HTMLElement;
      }
      stays = pastOwn(paragraph, stays);
      try {
        from.holders!.forEach(putHeld);
        putHeld(back);
        if (paragraphAfter(paragraph) !== back) {
          throw new Error("the merged paragraph does not follow");
        }
      } catch (error) {
        revert();
        throw error;
      }
      let node = stays === null ? paragraph.firstChild : stays.nextSibling;
      const moved: Node[] = [];
      while (node !== null) {
        const next = node.nextSibling;
        if (
          !isLineBox(node) &&
          !((node as Element).matches && (node as Element).matches(MARKER))
        ) {
          moved.push(node);
          back.insertBefore(node, lineBoxOf(back));
        }
        node = next;
      }
      undoLog.push(() => {
        const box = lineBoxOf(paragraph);
        moved.forEach((each) => {
          paragraph.insertBefore(each, box);
        });
      });
      from.rejoined!();
      removed.delete(String(idOf(back)));
      // taken from the end of @p paragraph since the merge
      removed.forEach((element) => {
        const left = element.odrRemovedFrom!;
        if (left.parent === paragraph && left.next === moved[0]) {
          left.next = null;
        }
      });
      refreshLineBox(paragraph);
      refreshLineBox(back);
      renumber();
    },
    revert,
  };
}

/// @p paragraph takes the children of the paragraph after it, which goes.
export function mergeParagraph(paragraph: HTMLElement): Step {
  let next: Removable | null = null;
  let listed = false;
  let undoLog: Undo[] = [];
  const op = {
    op: "mergeParagraph",
    paragraph: idOf(paragraph),
    next: idOf(paragraphAfter(paragraph)),
  };
  // its own, not one of a text box it holds
  const addressed = Array.from(
    paragraph.querySelectorAll("[data-odr-id]"),
  ).filter(
    (element) =>
      element.parentElement!.closest("x-p[data-odr-id]") === paragraph,
  );
  merges.set(
    op,
    addressed.length === 0 ? null : idOf(addressed[addressed.length - 1]),
  );
  return {
    ops: [op],
    apply() {
      undoLog = [];
      next = paragraphAfter(paragraph)!;
      const parent = next.parentNode as Element;
      listed = isListBox(parent);
      const at = next.nextSibling;
      undoLog.push(() => {
        parent.insertBefore(next!, at);
      });
      leaving(next);
      const from = next.odrRemovedFrom!;
      from.moved = [];
      from.holders = [];

      let node = next.firstChild;
      while (node !== null) {
        const following = node.nextSibling;
        if (
          !isLineBox(node) &&
          !((node as Element).matches && (node as Element).matches(MARKER))
        ) {
          (function (moved: Node, from: Node, back: Node | null) {
            undoLog.push(() => {
              from.insertBefore(moved, back);
            });
          })(node, next, following);
          paragraph.insertBefore(node, paragraph.lastChild);
          from.moved.push(node);
        }
        node = following;
      }
      from.rejoined = rejoin(paragraph, next, from.moved);
      undoLog.push(from.rejoined);
      parent.removeChild(next);
      removed.set(String(idOf(next)), next);
      // as the core does: the item and the lists that leaves empty go
      let box: Element = parent;
      while (isListBox(box) && box.firstElementChild === null) {
        (function (emptied: Node, holder: Node, after: Node | null) {
          undoLog.push(() => {
            holder.insertBefore(emptied, after);
          });
        })(box, box.parentNode!, box.nextSibling);
        leaving(box);
        from.holders.unshift(box);
        const above = box.parentNode as Element;
        above.removeChild(box);
        box = above;
      }
      refreshLineBox(paragraph);
      if (listed) {
        renumber();
      }
    },
    revert() {
      removed.delete(String(idOf(next!)));
      for (let i = undoLog.length - 1; i >= 0; --i) {
        undoLog[i]();
      }
      undoLog = [];
      refreshLineBox(paragraph);
      refreshLineBox(next!);
      if (listed) {
        renumber();
      }
    },
  };
}

/// Puts @p element's `style` attribute back to @p before.
function restoreStyle(element: Element, before: string | null) {
  // Chrome serialises a declaration set through `style` into an empty
  // attribute after a bare `removeAttribute`, so it is stated first
  element.setAttribute("style", before === null ? "" : before);
  if (before === null) {
    element.removeAttribute("style");
  }
}

/// The colour @p run states or takes from what it is in, null for automatic
/// or none; the computed one is also what a highlight, a link or the dark
/// sheet makes of it. Where null gives a link's colour back, an automatic
/// one is the black or white it shows.
function statedColor(run: HTMLElement) {
  for (
    let at: HTMLElement | null = run;
    at !== null && at !== root;
    at = at.parentElement
  ) {
    const color = at.style.color;
    if (
      /^var\(/.test(color) &&
      run.closest("a") !== null &&
      odr.editing.automaticColor(run) === "inherit"
    ) {
      const shown = getComputedStyle(run).getPropertyValue("--odr-auto-color");
      return shown.trim() === "#ffffff" ? "#ffffff" : "#000000";
    }
    if (color !== "") {
      return hexOf(color);
    }
  }
  return null;
}

/// States @p style on @p run as the renderer writes it; undo puts the
/// attribute back as it was.
export function setRunStyle(run: HTMLElement, style: TextStyle): Step {
  const before = run.getAttribute("style");
  const shown = styleOf(run);
  shown.color = statedColor(run);
  // the dark sheet shows none
  shown.highlight = hexOf(run.style.backgroundColor);
  const from: Partial<ShownTextStyle> = {};
  for (const key in style) {
    if (Object.prototype.hasOwnProperty.call(style, key)) {
      copyKey(from, shown, key as TextKey);
    }
  }
  // the wire has no unsized run
  if (from.size === null) {
    from.size = "12pt";
  }
  return {
    ops: [{ op: "setTextStyle", id: idOf(run), from, style }],
    apply() {
      paint(run, style);
    },
    revert() {
      restoreStyle(run, before);
    },
  };
}

/// States @p style on @p paragraph as `translate_paragraph_style` writes
/// it, a null `indent` or `firstLine` taking its own away; undo puts the
/// attribute back as it was.
export function setParagraphStyle(
  paragraph: HTMLElement,
  style: ParagraphStyle,
): Step {
  const before = paragraph.getAttribute("style");
  const from: ParagraphStyle = {};
  if (style.align !== undefined) {
    from.align = alignOf(paragraph) || "left";
  }
  if (style.indent !== undefined) {
    from.indent =
      paragraph.style.marginLeft === ""
        ? null
        : centimetres(indentOf(paragraph));
  }
  if (style.firstLine !== undefined) {
    from.firstLine =
      paragraph.style.textIndent === ""
        ? null
        : centimetres(pixels(window.getComputedStyle(paragraph).textIndent, 0));
  }
  return {
    ops: [
      {
        op: "setParagraphStyle",
        id: idOf(paragraph),
        from,
        style,
      },
    ],
    apply() {
      if (style.align !== undefined) {
        paragraph.style.textAlign = style.align;
      }
      if (style.indent !== undefined) {
        paragraph.style.marginLeft = style.indent === null ? "" : style.indent;
      }
      if (style.firstLine !== undefined) {
        paragraph.style.textIndent =
          style.firstLine === null ? "" : style.firstLine;
      }
    },
    revert() {
      restoreStyle(paragraph, before);
    },
  };
}

export function insertParagraph(
  after: HTMLElement,
  given?: ElementId,
): ParagraphStep {
  const id = given === undefined ? mint() : given;
  const paragraph = shellCopy(after, id);
  paragraph.appendChild(document.createElement("br"));
  return {
    paragraph,
    ops: [{ op: "insertParagraph", after: idOf(after), id }],
    apply() {
      after.parentNode!.insertBefore(paragraph, after.nextSibling);
    },
    revert() {
      paragraph.parentNode!.removeChild(paragraph);
    },
  };
}

// the values of `align`, which `setParagraphStyle` carries
export const alignments: Alignment[] = ["left", "center", "right", "justify"];

/// The first family of a computed `font-family`, unquoted.
function familyOf(computed: string) {
  return odr.firstFontFamily!(computed);
}

/// Where @p run sits against the baseline: `vertical-align` is not
/// inherited, so a wrapper up to the paragraph may state it.
function positionOf(run: Element) {
  let at: Element | null = run;
  for (; at !== null && at.tagName !== "X-P"; at = at.parentElement) {
    const align = window.getComputedStyle(at).verticalAlign;
    if (align === "super" || align === "sub") {
      return align;
    }
  }
  return "normal";
}

/// The style @p run shows, as the wire spells it; computed, so what a
/// wrapper or the paragraph gives it counts.
export function styleOf(run: Element): ShownTextStyle {
  const computed = window.getComputedStyle(run);
  const weight = computed.fontWeight;
  const lines = computed.textDecorationLine || computed.textDecoration || "";
  // the size the document states, not the one `odr.setTextScale` shows
  const px =
    parseFloat(computed.fontSize) / (odr.getTextScale ? odr.getTextScale() : 1);
  return {
    font: familyOf(computed.fontFamily),
    position: positionOf(run),
    bold: weight === "bold" || weight === "bolder" || Number(weight) >= 600,
    italic: computed.fontStyle === "italic" || computed.fontStyle === "oblique",
    underline: lines.indexOf("underline") !== -1,
    strikethrough: lines.indexOf("line-through") !== -1,
    highlight: hexOf(computed.backgroundColor),
    color: hexOf(computed.color),
    size: isNaN(px) ? null : `${String(Math.round(px * 75) / 100)}pt`,
  };
}

/// The alignment @p paragraph shows, as the wire spells it; `start` and
/// `end` resolved against its direction.
export function alignOf(paragraph: Element): Alignment | null {
  const computed = window.getComputedStyle(paragraph);
  const align = computed.textAlign;
  const rtl = computed.direction === "rtl";
  if (align === "start") {
    return rtl ? "right" : "left";
  }
  if (align === "end") {
    return rtl ? "left" : "right";
  }
  return alignments.indexOf(align as Alignment) === -1
    ? null
    : (align as Alignment);
}

/// Writes @p style into @p run's `style` attribute as `translate_text_style`
/// does: one `text-decoration` for both lines, none for a highlight removed.
function paint(run: HTMLElement, style: TextStyle) {
  const css = run.style;
  if (style.bold !== undefined) {
    css.fontWeight = style.bold ? "bold" : "normal";
  }
  if (style.italic !== undefined) {
    css.fontStyle = style.italic ? "italic" : "normal";
  }
  if (style.underline !== undefined || style.strikethrough !== undefined) {
    const shown = styleOf(run);
    const underline =
      style.underline !== undefined ? style.underline : shown.underline;
    const strikethrough =
      style.strikethrough !== undefined
        ? style.strikethrough
        : shown.strikethrough;
    const lines = [];
    if (underline) {
      lines.push("underline");
    }
    if (strikethrough) {
      lines.push("line-through");
    }
    if (lines.length === 0) {
      css.removeProperty("text-decoration");
    } else {
      css.textDecoration = lines.join(" ");
    }
  }
  if (style.color === null) {
    css.color = odr.editing.automaticColor(run);
  } else if (style.color !== undefined) {
    css.color = style.color;
  }
  if (style.highlight !== undefined) {
    if (style.highlight === null) {
      css.removeProperty("background-color");
      css.removeProperty("--odr-auto-color");
    } else {
      css.backgroundColor = style.highlight;
      const rgb = parseInt(style.highlight.slice(1), 16);
      const dark =
        299 * (rgb >> 16) + 587 * ((rgb >> 8) & 255) + 114 * (rgb & 255) <
        128000;
      css.setProperty("--odr-auto-color", dark ? "#ffffff" : "initial");
    }
  }
  if (style.size !== undefined) {
    css.fontSize = style.size;
  }
  if (style.font !== undefined) {
    css.fontFamily = `"${style.font.replace(/["\\]/g, "\\$&")}"`;
  }
  if (style.position !== undefined) {
    css.verticalAlign =
      style.position === "normal" ? "baseline" : style.position;
  }
}

// the properties the renderer writes a frame's box into, by `setFrameBox`
// key
export const boxProperties: Record<
  BoxKey,
  "left" | "top" | "width" | "height"
> = {
  x: "left",
  y: "top",
  width: "width",
  height: "height",
};

/// States @p box, lengths by `setFrameBox` key, on @p frame.
export function setFrameBox(frame: HTMLElement, box: Partial<Box>): Step {
  const before: Partial<Box> = {};
  const from: Partial<Box> = {};
  const shown = shownOf(frame)!;
  const laidOut = {
    x: shown.offsetLeft,
    y: shown.offsetTop,
    width: shown.offsetWidth,
    height: shown.offsetHeight,
  };
  (Object.keys(box) as BoxKey[]).forEach((key) => {
    before[key] = frame.style[boxProperties[key]];
    // the op states a length also where the file leaves it open
    from[key] = /\d/.test(before[key]!)
      ? before[key]
      : centimetres(laidOut[key]);
  });
  const assign = function (lengths: Partial<Box>) {
    (Object.keys(lengths) as BoxKey[]).forEach((key) => {
      frame.style[boxProperties[key]] = lengths[key]!;
    });
  };
  return {
    ops: [{ op: "setFrameBox", id: idOf(frame), from, box }],
    apply() {
      assign(box);
    },
    revert() {
      assign(before);
    },
  };
}

/// What shows @p element of the model, itself outside a view's pages.
export function shownOf(element: Element): HTMLElement | null {
  const view = viewAdapter();
  return (view ? view.shown(element) : element) as HTMLElement | null;
}

// A new slide or text box clones a template, the renderer's output for what
// an insert copies (`structure-editing.md` section 6).

export function slideTemplates() {
  return Array.from(
    document.querySelectorAll<HTMLTemplateElement>(
      "template.odr-slide-template",
    ),
  );
}

/// A clone of @p template: a created id on each element its @p attributes
/// list, every other id dropped. @p given holds the ids per attribute that
/// another participant created them under, null for fresh ones.
function instantiate(
  template: HTMLTemplateElement,
  attributes: string[],
  given: Record<string, ElementId[]> | null,
): Instance {
  const fragment = template.content.cloneNode(true) as DocumentFragment;
  const fresh: Record<string, HTMLElement> = {};
  const minted: Record<string, ElementId[]> = {};
  attributes.forEach((attribute) => {
    minted[attribute] = (template.getAttribute(attribute) || "")
      .split(" ")
      .filter((id) => id !== "")
      .map((id, at) => {
        const element = fragment.querySelector<HTMLElement>(
          `[data-odr-id="${id}"]`,
        );
        const created = given === null ? mint() : given[attribute][at];
        if (element !== null) {
          fresh[created] = element;
        }
        return created;
      });
  });
  fragment.querySelectorAll("[data-odr-id]").forEach((element) => {
    element.removeAttribute("data-odr-id");
  });
  Object.keys(fresh).forEach((id) => {
    fresh[id].setAttribute("data-odr-id", id);
  });
  return { fragment, ids: minted, elements: fresh };
}

/// The step that puts a slide of the @p layout -th template at @p index;
/// @p given is the op of another participant's, for its ids.
export function slideInsertion(
  index: number,
  layout: number,
  given?: Op,
): SlideStep {
  const all = pages();
  const page = instantiate(
    slideTemplates()[layout],
    ["data-odr-frames", "data-odr-paragraphs"],
    given === undefined
      ? null
      : {
          "data-odr-frames": given.frames,
          "data-odr-paragraphs": given.paragraphs,
        },
  );
  const id = given === undefined ? mint() : given.id;
  const slide = page.fragment.querySelector<HTMLElement>(".odr-page-outer")!;
  slide.setAttribute("data-odr-page", String(id));
  // a page background's rule may come with it
  const nodes = Array.from(page.fragment.childNodes);
  const parent = all[0].parentNode!;
  const before =
    index < all.length ? all[index] : all[all.length - 1].nextSibling;
  return {
    slide,
    ops: [
      {
        op: "insertSlide",
        index,
        layout,
        id,
        frames: page.ids["data-odr-frames"],
        paragraphs: page.ids["data-odr-paragraphs"],
      },
    ],
    apply() {
      nodes.forEach((node) => {
        parent.insertBefore(node, before);
      });
    },
    revert() {
      nodes.forEach((node) => {
        parent.removeChild(node);
      });
    },
  };
}

export function slideRemoval(slide: HTMLElement): Step {
  const parent = slide.parentNode!;
  const next = slide.nextSibling;
  const id = pageIdOf(slide);
  return {
    ops: [{ op: "removeSlide", page: id }],
    apply() {
      leaving(slide);
      removed.set(String(id), slide);
      parent.removeChild(slide);
    },
    revert() {
      removed.delete(String(id));
      parent.insertBefore(slide, next);
    },
  };
}

export function slideMove(slide: HTMLElement, index: number): Step {
  const parent = slide.parentNode!;
  const next = slide.nextSibling;
  const all = pages();
  const others = all.filter((page) => page !== slide);
  const before =
    index < others.length
      ? others[index]
      : others[others.length - 1].nextSibling;
  return {
    ops: [
      {
        op: "moveSlide",
        page: pageIdOf(slide),
        from: all.indexOf(slide),
        index,
      },
    ],
    apply() {
      parent.insertBefore(slide, before);
    },
    revert() {
      parent.insertBefore(slide, next);
    },
  };
}

/// The step that puts a text box at @p box on @p page; @p given is the op
/// of another participant's, for its ids.
export function textBoxInsertion(
  page: HTMLElement,
  box: Box,
  given?: Op,
): FrameStep {
  const made = instantiate(
    document.querySelector<HTMLTemplateElement>(
      "template.odr-text-box-template",
    )!,
    ["data-odr-frame", "data-odr-paragraph"],
    given === undefined
      ? null
      : {
          "data-odr-frame": [given.id],
          "data-odr-paragraph": [given.paragraph],
        },
  );
  const frameId = made.ids["data-odr-frame"][0];
  const frame = made.elements[frameId];
  frame.style.left = box.x;
  frame.style.top = box.y;
  frame.style.width = box.width;
  frame.style.height = box.height;
  return {
    frame,
    ops: [
      {
        op: "insertTextBox",
        page: pageIdOf(page),
        x: box.x,
        y: box.y,
        width: box.width,
        height: box.height,
        id: frameId,
        paragraph: made.ids["data-odr-paragraph"][0],
      },
    ],
    apply() {
      page.insertBefore(frame, given === undefined ? null : unordered(page));
    },
    revert() {
      page.removeChild(frame);
    },
  };
}
