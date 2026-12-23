// The text editor, which `start.ts` attaches to `odr.editing`. It owns the
// edit: it cancels what the browser was about to do and splices the source
// itself, so the markup stays what the renderer wrote. See
// `docs/design/document-editing.md`.
//
// This part is the document in the page: its runs, paragraphs and pages, and
// the ids that name them.

import { odr } from "../odr.ts";
import type { Boundary, SourceSelection } from "../odr.ts";
import type { EditRefusedReason, ElementId } from "../../page-api";
import { placeOf, pointIn } from "./caret.ts";
import type { Place, Span } from "./caret.ts";
import { markFrames } from "./frames.ts";
import { done } from "./history.ts";
import { state } from "./state.ts";
import { pixels } from "./values.ts";

/// A selection between places of the document's own elements.
interface PlaceSelection {
  anchor: Place;
  focus: Place;
}

/// The selection a step goes back to, as the view or `plainView` took it.
export type StepSelection = SourceSelection | PlaceSelection;

/// What an edit asks of the view, or of `plainView` without one.
export interface SelectionView {
  begin(): void;
  end(): void;
  capture(): StepSelection | null;
  restore(selection?: StepSelection | null): void;
}

export const root = document.body;

/// What holds the document's elements: the page, or the source a view
/// projects.
export function modelRoot() {
  return viewAdapter() ? odr.documentView!.source : root;
}

export function viewAdapter() {
  return odr.documentView && odr.documentView.active()
    ? odr.documentView
    : null;
}

export function withView<T>(action: () => T): T {
  let view: SelectionView | null = viewAdapter();
  view = view || plainView;
  const before = view.capture(),
    first = done.length;
  ++held;
  view.begin();
  try {
    return action();
  } finally {
    const after = view.capture();
    for (let i = first; i < done.length; ++i) {
      if (!done[i].selectionBefore) {
        done[i].selectionBefore = before;
        done[i].selectionAfter = after;
      }
    }
    view.end();
    --held;
    if (held === 0 && unheard) {
      logChanged();
    }
  }
}

// gestures under way, and whether one changed the log: a host hears of a
// gesture once, as reading the log takes in all of it
let held = 0;
let unheard = false;

export function logChanged() {
  unheard = held > 0;
  if (!unheard) {
    odr.editing.changed();
    markFrames(selectedPage());
  }
}

// the selection in the document's own elements, where no view projects them
export const plainView: SelectionView = {
  begin() {},
  end() {},
  capture() {
    const at = window.getSelection();
    if (at === null || at.anchorNode === null) return null;
    const anchor = placeOf(at.anchorNode, at.anchorOffset, "start");
    const focus = placeOf(at.focusNode!, at.focusOffset, "end");
    return anchor && focus ? { anchor, focus } : null;
  },
  restore(at: PlaceSelection | null | undefined) {
    if (!at) return;
    const point = function (place: Place): Boundary {
      return place.run === null ? [place.paragraph, 0] : pointIn(place);
    };
    const a = point(at.anchor);
    const f = point(at.focus);
    window.getSelection()!.setBaseAndExtent(a[0], a[1], f[0], f[1]);
  },
};

function sourcePointOf(place: Place) {
  return { element: place.run ?? place.paragraph, offset: place.offset };
}

/// Puts the selection back to @p at. The page may have been paginated or
/// not when it was taken, whatever it is now.
export function restoreSelection(at: StepSelection | null | undefined) {
  if (!at) return;
  if (!("run" in at.anchor)) {
    odr.documentView!.restore(at as SourceSelection);
    return;
  }
  const places = at as PlaceSelection;
  const view = viewAdapter();
  if (view) {
    view.restore({
      anchor: sourcePointOf(places.anchor),
      focus: sourcePointOf(places.focus),
    });
  } else {
    plainView.restore(places);
  }
}

export function selectSource(range: Range) {
  const view = viewAdapter();
  if (view) {
    view.select(range);
    return;
  }
  const selection = window.getSelection()!;
  selection.removeAllRanges();
  selection.addRange(range);
}

// ---------------------------------------------------------------- address

// ids for the elements this page creates, `<client>:<n>`; the render wrote
// numbers, and replay tells the two apart by the type. A page that is not
// connected draws its client, as the document remembers every id it created.
let lastMinted = 0;

export function mint() {
  return `${state.client}:${++lastMinted}`;
}

/// The id @p text spells: a number the render wrote, else a created id.
function idFrom(text: string): ElementId {
  return /^[0-9]+$/.test(text) ? Number(text) : text;
}

export function idOf(element: Element): ElementId;
export function idOf(element: Element | null): ElementId | null;
export function idOf(element: Element | null) {
  return element === null ? null : idFrom(element.getAttribute("data-odr-id")!);
}

export function pageIdOf(page: Element) {
  return idFrom(page.getAttribute("data-odr-page")!);
}

/// The run @p node sits in, or null where it sits outside every run. A
/// paragraph carries an address too, so the tag is part of the question.
export function runOf(node: Node | null | undefined) {
  if (node === null || node === undefined) {
    return null;
  }
  const element = node.nodeType === 1 ? (node as Element) : node.parentElement;
  return element === null
    ? null
    : element.closest<HTMLElement>("x-s[data-odr-id]");
}

/// What wraps a field: its text has no address, so no edit reaches into it.
export const FIELD = 'x-s[contenteditable="false"]';

/// What a paragraph shows that no edit names: its list or heading marker.
export const MARKER = "x-s.odr-list-marker,x-s.odr-heading-marker";

/// A line drawn over the text: it takes no room, and a caret passes it.
export const LINE =
  '.odr-stroke[style*="position:absolute"],' +
  '.odr-stroke[style*="position: absolute"]';

/// Whether @p node holds nothing that takes room in its paragraph.
export function takesNoRoom(node: Node): boolean {
  return (
    node.nodeType === 1 &&
    ((node as Element).matches(LINE) ||
      (node.nodeName === "X-S" &&
        !(node as Element).hasAttribute("data-odr-id") &&
        Array.from(node.childNodes).every(takesNoRoom)))
  );
}

/// The field @p node sits in, or null.
export function fieldOf(node: Node | null | undefined) {
  if (node === null || node === undefined) {
    return null;
  }
  const element = node.nodeType === 1 ? (node as Element) : node.parentElement;
  return element === null ? null : element.closest<HTMLElement>(FIELD);
}

export function paragraphOf(node: Node | null | undefined) {
  if (node === null || node === undefined) {
    return null;
  }
  const element = node.nodeType === 1 ? (node as Element) : node.parentElement;
  return element === null
    ? null
    : element.closest<HTMLElement>("x-p[data-odr-id]");
}

/// The runs of @p paragraph, in document order - one under a span or a link
/// counts as the paragraph's, one of a comment or text box it holds not.
export function runsOf(paragraph: Element) {
  return Array.from(
    paragraph.querySelectorAll<HTMLElement>("x-s[data-odr-id]"),
  ).filter((run) => paragraphOf(run) === paragraph);
}

// ------------------------------------------------------------------- page

/// Whether @p node is a line box: a `<br>` or `<wbr>` without an address,
/// which a line break carries.
export function isLineBox(node: Node) {
  return (
    (node.nodeName === "BR" || node.nodeName === "WBR") &&
    !(node as Element).hasAttribute("data-odr-id")
  );
}

/// The line box @p paragraph ends with, or null.
export function lineBoxOf(paragraph: Node) {
  const last = paragraph.lastChild;
  return last !== null && isLineBox(last) ? last : null;
}

/// The line breaks of @p paragraph, not of a text box it holds.
export function breaksOf(paragraph: Element) {
  return Array.from(
    paragraph.querySelectorAll<HTMLElement>("br[data-odr-id]"),
  ).filter((lineBreak) => paragraphOf(lineBreak) === paragraph);
}

/// The last line break of @p paragraph where nothing a reader sees follows
/// it, else null.
export function trailingBreakOf(paragraph: Element) {
  const breaks = breaksOf(paragraph);
  if (breaks.length === 0) {
    return null;
  }
  const last = breaks[breaks.length - 1];
  const tail = document.createRange();
  tail.setStartAfter(last);
  tail.setEnd(paragraph, paragraph.childNodes.length);
  const fragment = tail.cloneContents();
  return fragment.textContent === "" &&
    fragment.querySelector(`[data-odr-id],img,${FIELD}`) === null
    ? last
    : null;
}

/// The renderer ends a paragraph with `<br>` where its last line holds
/// nothing and `<wbr>` where it holds something; keeping to that makes an
/// edited page look like a freshly rendered one.
export function refreshLineBox(paragraph: Element) {
  let box;
  while ((box = lineBoxOf(paragraph)) !== null) {
    paragraph.removeChild(box);
  }
  // a picture is content the same way text is, as the renderer has it
  const holds =
    paragraph.textContent !== "" ||
    !Array.from(paragraph.children).every(takesNoRoom);
  const blank = !holds || trailingBreakOf(paragraph) !== null;
  paragraph.appendChild(document.createElement(blank ? "br" : "wbr"));
}

/// A copy of @p element carrying what it looks like and none of what it
/// holds. @p id is null for a wrapper no operation names.
export function shellCopy<T extends Element>(element: T, id: ElementId | null) {
  const copy = element.cloneNode(false) as T;
  copy.removeAttribute("data-odr-flow-break");
  if (id === null) {
    copy.removeAttribute("data-odr-id");
  } else {
    copy.setAttribute("data-odr-id", String(id));
  }
  return copy;
}

/// Whether @p element is a list or a list item, the edges a merge reaches
/// across.
export function isListBox(element: Element | null): element is HTMLDivElement {
  return (
    element !== null &&
    element.nodeName === "DIV" &&
    (element.classList.contains("odr-list") ||
      element.classList.contains("odr-list-item"))
  );
}

/// The paragraph beside @p paragraph, before it where @p direction is
/// negative: its sibling, or past the ends of the lists and items around
/// them. An item that holds nothing is passed where @p overEmpty is set, else
/// ends the search. Null where there is none.
export function paragraphBeside(
  paragraph: Element,
  direction: number,
  overEmpty: boolean,
) {
  const sibling =
    direction < 0 ? "previousElementSibling" : "nextElementSibling";
  const child = direction < 0 ? "lastElementChild" : "firstElementChild";
  let at: Element | null = paragraph;
  do {
    while (at![sibling] === null) {
      at = at!.parentElement;
      if (!isListBox(at)) {
        return null;
      }
    }
    at = at![sibling];
    while (isListBox(at) && at[child] !== null) {
      at = at[child];
    }
  } while (overEmpty && isListBox(at));
  return at!.tagName === "X-P" ? (at as HTMLElement) : null;
}

/// The paragraph a merge into @p paragraph takes, as the core finds it.
export function paragraphAfter(paragraph: Element) {
  return paragraphBeside(paragraph, 1, true);
}

/// The paragraph whose `paragraphAfter` @p paragraph is.
export function paragraphBefore(paragraph: Element) {
  return paragraphBeside(paragraph, -1, true);
}

/// The element @p id names in the model, the page or the source a view
/// projects; null where there is none.
export function addressed(id: ElementId | null) {
  return modelRoot().querySelector<HTMLElement>(
    `[data-odr-id="${String(id)}"]`,
  );
}

/// Puts @p element back into @p parent before @p at, or ahead of the line
/// box where @p at went: a merge in the same gesture replaces the box.
export function putBack(parent: Node, element: Node, at: Node | null) {
  if (at !== null && at.parentNode === parent) {
    parent.insertBefore(element, at);
    return;
  }
  const box = parent.nodeName === "X-P" ? lineBoxOf(parent) : null;
  parent.insertBefore(element, box);
  if (parent.nodeName === "X-P") {
    refreshLineBox(parent as Element);
  }
}

/// The left margin @p paragraph shows, in pixels.
export function indentOf(paragraph: Element) {
  return pixels(window.getComputedStyle(paragraph).marginLeft, 0);
}

/// Whether the file can hold @p name, a `format` key of
/// `data-odr-formats` or an insert of `data-odr-inserts`; an attribute
/// that is not there allows all.
export function offers(attribute: string, name: string) {
  const listed = document.body.getAttribute(attribute);
  return listed === null || listed.split(" ").indexOf(name) !== -1;
}

/// In scope `paragraph` an edit starts and ends in one paragraph.
export function outOfScope(at: Span) {
  return (
    odr.editing.scope() === "paragraph" &&
    at.start.paragraph !== at.end.paragraph
  );
}

export function refuse(
  event: Event | null,
  reason: EditRefusedReason,
  at: Span | null,
) {
  if (event !== null && event.cancelable) {
    event.preventDefault();
  }
  // the id keeps two refusals apart, so the same key in one run and then in
  // another is heard twice
  odr.editing.refuse(reason, {
    id: at === null || at.start.run === null ? null : idOf(at.start.run),
  });
}

export function pages() {
  return Array.from(
    document.querySelectorAll<HTMLElement>(".odr-pages > [data-odr-page]"),
  );
}

/// The page the selection starts in, or null.
export function selectedPage() {
  const selection = window.getSelection();
  if (selection === null || selection.rangeCount === 0) {
    return null;
  }
  const node = selection.getRangeAt(0).startContainer;
  const element = node.nodeType === 1 ? (node as Element) : node.parentElement;
  return element === null
    ? null
    : element.closest<HTMLElement>("[data-odr-page]");
}

/// What shows @p element of the model, itself outside a view's pages.
export function shownOf(element: Element): HTMLElement | null {
  const view = viewAdapter();
  return (view ? view.shown(element) : element) as HTMLElement | null;
}

/// The element of the model @p element shows; null for none, as in the
/// header of a page.
export function modelOf(element: HTMLElement): HTMLElement | null {
  const view = viewAdapter();
  if (!view) {
    return element;
  }
  const shown = element.closest("[data-odr-source-id]");
  const record = shown === null ? undefined : view.mapping(shown);
  return record === undefined ? null : (record.source as HTMLElement);
}
