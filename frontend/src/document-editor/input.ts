// What the reader types, pastes and composes, turned into steps.

import { odr } from "../odr.ts";
import type { Op } from "../odr.ts";
import type { ListType } from "../../page-api";
import {
  root,
  viewAdapter,
  withView,
  plainView,
  selectSource,
  idOf,
  FIELD,
  MARKER,
  paragraphOf,
  runsOf,
  isLineBox,
  breaksOf,
  trailingBreakOf,
  refreshLineBox,
  isListBox,
  paragraphAfter,
  paragraphBefore,
  offers,
  outOfScope,
  refuse,
} from "./model.ts";
import type { SelectionView, StepSelection } from "./model.ts";
import {
  isCollapsed,
  samePlace,
  pointIn,
  placeCaret,
  showsNothing,
  boundaryBetween,
  gapOf,
  besideOf,
  contentsOf,
  holdsField,
  holdsContent,
  rangeBetween,
  rangeOf,
  removableWhole,
  coversOnlyText,
  paragraphsBetween,
  runAfter,
  takingBreak,
  boundary,
  selectedWhole,
} from "./caret.ts";
import type { Place, RunEdge, RunPlace, Span } from "./caret.ts";
import { listOf, isBare, setParagraphList } from "./lists.ts";
import {
  textOps,
  setRunText,
  insertRun,
  appendRun,
  insertLineBreak,
  styledLineOf,
  removeElement,
  splitParagraph,
  mergeParagraph,
  insertParagraph,
} from "./steps.ts";
import type { ElementStep, NodePlace, TextChange, Where } from "./steps.ts";
import { done, perform, record } from "./session.ts";
import {
  toggling,
  aligning,
  markRange,
  dropPending,
  pendingApplies,
  listTargets,
  shiftLevels,
  format,
  toggle,
  applyPending,
} from "./format.ts";
import { removeWhole } from "./start.ts";
import { state } from "./state.ts";

/// A run the browser may write into, with where it sat and what it held.
interface WatchedRun {
  run: HTMLElement;
  paragraph: HTMLElement;
  places: NodePlace[];
  before: string;
  selection: StepSelection | null;
}

interface RunChange extends TextChange {
  run: HTMLElement;
}

/// Composed text the browser took away, for the final text to replace.
interface Commit {
  start: Place;
  end: RunPlace;
  gesture: number;
}

// ------------------------------------------------------------------ edits

/// Replaces what @p at covers with @p text, and answers where the caret
/// then sits. One run, several runs, or several paragraphs - the last case
/// merges what is left of the two ends into one paragraph.
function replaceRange(at: Span, text: string): Place | null {
  const start = at.start;
  const end = at.end;

  if (at.lineBreak !== undefined) {
    perform(removeElement(at.lineBreak));
    return text === "" ? start : replaceRange({ start, end: start }, text);
  }

  // the boundary alone goes, so what either paragraph holds moves with it
  if (at.boundary === true) {
    perform(mergeParagraph(start.paragraph));
    // an empty paragraph took the runs of the next, so the caret opens them
    const opened = runsOf(start.paragraph)[0];
    const joined: Place =
      start.run === null && opened !== undefined
        ? { run: opened, offset: 0, paragraph: start.paragraph }
        : start;
    return text === ""
      ? joined
      : replaceRange({ start: joined, end: joined }, text);
  }

  // Everything the range covers has to be expressible before any of it is
  // applied, or a refusal would leave half an edit on the page.
  const between =
    start.paragraph === end.paragraph
      ? []
      : paragraphsBetween(start.paragraph, end.paragraph);
  if (between === null) {
    return null;
  }
  if (start.run !== end.run || start.paragraph !== end.paragraph) {
    // an end has to be a run or an empty paragraph, and what lies between
    // has to be text
    if (!isEndOf(start, end) || !isEndOf(end, start)) {
      return null;
    }
    if (!coversOnlyText(start, end)) {
      return null;
    }
    // a field would stay while the text around it goes; the boundary alone
    // merges, and a field beside it moves with its paragraph
    if (
      holdsField(rangeBetween(start, end)) &&
      !(text === "" && onlyBoundary(start, end))
    ) {
      return null;
    }
  }

  if (start.paragraph !== end.paragraph) {
    return joinOver(start, end, between, text);
  }

  if (start.run === null) {
    if (text === "") {
      return start;
    }
    // a paragraph holding no run at all: the text opens one
    const opened = perform(appendRun(start.paragraph, text));
    return {
      run: opened.run,
      offset: text.length,
      paragraph: start.paragraph,
    };
  }

  const head = start.run.textContent.slice(0, start.offset);
  const caret: Place = {
    run: start.run,
    offset: head.length + text.length,
    paragraph: start.paragraph,
  };

  if (start.run === end.run) {
    perform(
      setRunText(
        start.run,
        head + text + end.run.textContent.slice(end.offset),
      ),
    );
    return caret;
  }

  const tail = end.run!.textContent.slice(end.offset);
  perform(setRunText(start.run, head + text));

  removeRunsBetween(start.paragraph, start.run, end.run);
  perform(setRunText(end.run!, tail));
  return caret;
}

/// Whether @p place can end a range that reaches to @p other.
function isEndOf(place: Place, other: Place) {
  return (
    place.run !== null ||
    (place.paragraph !== other.paragraph && showsNothing(place.paragraph))
  );
}

/// `replaceRange` over several paragraphs: what is left of each end joins,
/// and what lies @p between goes whole.
function joinOver(
  start: Place,
  end: Place,
  between: HTMLElement[],
  text: string,
): Place | null {
  if (start.run !== null) {
    const head = start.run.textContent.slice(0, start.offset);
    perform(setRunText(start.run, head + text));
    removeRunsBetween(start.paragraph, start.run, null);
  }
  if (end.run !== null) {
    const tail = end.run.textContent.slice(end.offset);
    removeRunsBetween(end.paragraph, null, end.run);
    perform(setRunText(end.run, tail));
  }

  // one in a list empties and merges, which takes its item along
  for (let i = 0; i < between.length; ++i) {
    if (isListBox(between[i].parentElement)) {
      removeRunsBetween(between[i], null, null);
      perform(mergeParagraph(start.paragraph));
    } else {
      perform(removeElement(between[i]));
    }
  }
  perform(mergeParagraph(start.paragraph));

  if (start.run !== null) {
    return {
      run: start.run,
      offset: start.offset + text.length,
      paragraph: start.paragraph,
    };
  }
  // the empty paragraph took what was left of the end
  const caret = {
    run: end.run,
    offset: 0,
    paragraph: start.paragraph,
  } as Place;
  return text === "" ? caret : replaceRange({ start: caret, end: caret }, text);
}

/// Whether @p start is the end of a paragraph and @p end the start of the
/// next, with nothing between them but fields, markers and line boxes.
function onlyBoundary(start: Place, end: Place) {
  if (
    start.run === null ||
    end.run === null ||
    start.paragraph === end.paragraph ||
    paragraphAfter(start.paragraph) !== end.paragraph ||
    end.offset !== 0 ||
    start.offset < start.run.textContent.length
  ) {
    return false;
  }
  const probe = document.createRange();
  probe.setStartAfter(start.run);
  probe.setEndBefore(end.run);
  const fragment = contentsOf(probe, `${FIELD},${MARKER}`);
  if (/\S/.test(fragment.textContent)) {
    return false;
  }
  const addressed = fragment.querySelectorAll("[data-odr-id]");
  for (let i = 0; i < addressed.length; ++i) {
    if (addressed[i].tagName !== "X-P") {
      return false;
    }
  }
  return true;
}

/// What @p paragraph holds that an operation can name, in document order:
/// its runs, and anything a range takes away whole.
function addressedIn(paragraph: Element) {
  return Array.from(
    paragraph.querySelectorAll<HTMLElement>("[data-odr-id]"),
  ).filter(
    (element) =>
      (element.tagName === "X-S" || removableWhole(element)) &&
      paragraphOf(element) === paragraph,
  );
}

/// Removes what @p paragraph holds strictly between @p after and @p before;
/// a null end means from the first, or to the last.
function removeRunsBetween(
  paragraph: Element,
  after: HTMLElement | null,
  before: HTMLElement | null,
) {
  const held = addressedIn(paragraph);
  const from = after === null ? 0 : held.indexOf(after) + 1;
  const to = before === null ? held.length : held.indexOf(before);
  for (let i = from; i < to; ++i) {
    perform(removeElement(held[i]));
  }
}

/// Whether a field sits right before @p place. A paragraph splits after a
/// run, so a split there would move the field.
function followsField(place: Place) {
  return (
    place.run !== null &&
    place.offset === 0 &&
    holdsField(besideOf(place.run, -1))
  );
}

/// Whether a field sits right after @p place.
function precedesField(place: Place) {
  return (
    place.run !== null &&
    place.offset === place.run.textContent.length &&
    holdsField(besideOf(place.run, 1))
  );
}

/// Enter: what the caret covers goes, and the paragraph splits where it
/// then sits. Answers where the caret lands, which is the head of the new
/// paragraph.
export function splitAt(at: Span): Place | null {
  // refused before anything changes
  if (followsField(at.start)) {
    return null;
  }
  const caret = replaceRange(at, "");
  if (caret === null) {
    return null;
  }
  const paragraph = caret.paragraph;

  if (caret.run === null) {
    const empty = perform(insertParagraph(paragraph));
    return { paragraph: empty.paragraph, run: null, offset: 0 };
  }

  let after: HTMLElement | null = caret.run;
  if (caret.offset >= caret.run.textContent.length) {
    // the caret is at the end of its run: nothing has to be cut
  } else if (caret.offset === 0) {
    const runs = runsOf(paragraph);
    const before = runs.indexOf(caret.run) - 1;
    after = before < 0 ? null : runs[before];
  } else {
    const whole = caret.run.textContent;
    perform(setRunText(caret.run, whole.slice(0, caret.offset)));
    perform(insertRun(caret.run, "after", whole.slice(caret.offset)));
  }

  const split = perform(splitParagraph(paragraph, after));
  const tailRuns = runsOf(split.tail!);
  return {
    paragraph: split.tail!,
    run: tailRuns.length === 0 ? null : tailRuns[0],
    offset: 0,
  };
}

/// What the caret covers goes, and what `make(anchor, where)` makes goes
/// where it then sits, cutting the run there. Answers where the caret
/// lands: past it, which `after` names where no run follows.
export function insertAt(
  at: Span,
  make: (anchor: HTMLElement, where: Where) => ElementStep,
): Place | null {
  const caret = replaceRange(at, "");
  if (caret === null) {
    return null;
  }
  const run = caret.run;
  const paragraph = caret.paragraph;
  const past = function (element: HTMLElement): Place {
    return { run: null, offset: 0, paragraph, after: element };
  };
  if (run === null) {
    return past(perform(make(paragraph, "parent")).element);
  }
  if (caret.offset === 0) {
    perform(make(run, "before"));
    return caret;
  }
  const text = run.textContent;
  if (caret.offset < text.length) {
    perform(setRunText(run, text.slice(0, caret.offset)));
    const tail = perform(insertRun(run, "after", text.slice(caret.offset)));
    perform(make(run, "after"));
    return { run: tail.run, offset: 0, paragraph };
  }
  const made = perform(make(run, "after"));
  const next = runAfter(run);
  return next !== null && next.paragraph === paragraph
    ? { run: next.run, offset: 0, paragraph }
    : past(made.element);
}

/// Shift+Enter: a line break at the caret.
function breakLineAt(at: Span) {
  return insertAt(at, insertLineBreak);
}

/// Puts the caret where an edit left it: in a run, past a line break, or in
/// a paragraph holding no run, which has nowhere but itself.
export function restore(caret: Place) {
  if (caret.run !== null) {
    placeCaret(caret.run, caret.offset);
    return;
  }
  const range = document.createRange();
  if (caret.after !== undefined) {
    range.setStartAfter(styledLineOf(caret.after) || caret.after);
  } else {
    range.setStart(caret.paragraph, 0);
  }
  range.collapse(true);
  selectSource(range);
}

// ------------------------------------------------------------------- gate

// Every edit is one of two shapes: a range replaced by some text, or a
// paragraph split where the caret sits. `text` reads what to put in.
const replacing: Record<string, (event: InputEvent) => string> = {
  insertText: odr.editing.insertedText,
  insertReplacementText: odr.editing.insertedText,
  deleteContent: empty,
  deleteContentBackward: empty,
  deleteContentForward: empty,
  deleteByCut: empty,
  deleteWordBackward: empty,
  deleteWordForward: empty,
  deleteSoftLineBackward: empty,
  deleteSoftLineForward: empty,
  deleteHardLineBackward: empty,
  deleteHardLineForward: empty,
  deleteEntireSoftLine: empty,
};

function empty() {
  return "";
}

// A delete whose range the browser did not state is one character, in the
// direction the key names. The word and line deletes are not on this list:
// guessing where a word ends would take away text the reader did not name.
const extending: Record<string, number> = {
  deleteContentBackward: -1,
  deleteContentForward: 1,
};

/// The run before @p run, reaching into the paragraph before where it is
/// the first - which is what Backspace at a paragraph start does.
function runBefore(run: HTMLElement): RunEdge | null {
  const paragraph = paragraphOf(run)!;
  const runs = runsOf(paragraph);
  const at = runs.indexOf(run);
  if (at > 0) {
    return { run: runs[at - 1], paragraph };
  }
  const previous = paragraphBefore(paragraph);
  if (previous === null) {
    return null;
  }
  const before = runsOf(previous);
  return before.length === 0
    ? null
    : { run: before[before.length - 1], paragraph: previous };
}

/// The line break or picture between @p run and the run beside it on the
/// @p direction side, nearest to @p run; null where there is none.
function objectBeside(run: HTMLElement, direction: number) {
  const gap = besideOf(run, direction);
  const paragraph = paragraphOf(run)!;
  const breaks = breaksOf(paragraph);
  // one at the paragraph's edge moves along as the boundary goes
  const beside = direction < 0 ? runBefore(run) : runAfter(run);
  const inside = beside !== null && beside.paragraph === paragraph;
  const objects = addressedIn(paragraph).filter(
    (element) =>
      gap.intersectsNode(element) &&
      (breaks.indexOf(element) !== -1 ||
        (inside &&
          removableWhole(element) &&
          element.querySelector("img") !== null)),
  );
  // the frame around a picture comes ahead of what it holds
  const nearest = objects[direction < 0 ? objects.length - 1 : 0];
  return nearest === undefined
    ? null
    : objects.find((object) => object.contains(nearest))!;
}

/// Grows a collapsed range by the one character a delete key takes, or by
/// the line break or paragraph boundary it stands at - which takes no
/// character. Null where there is nothing to take.
function extendForDelete(at: Span, direction: number): Span | null {
  if (at.lineBreak !== undefined || !isCollapsed(at)) {
    return at;
  }
  const place = at.start;
  if (place.run === null) {
    // past a line break no run follows
    const trailing = direction < 0 ? trailingBreakOf(place.paragraph) : null;
    if (trailing === null) {
      // Backspace past content no run carries, a picture, is not the key's
      if (direction < 0 && !showsNothing(place.paragraph)) {
        return null;
      }
      const other =
        direction < 0
          ? paragraphBefore(place.paragraph)
          : paragraphAfter(place.paragraph);
      if (other === null) {
        return null;
      }
      return direction < 0
        ? boundaryBetween(other, place.paragraph)
        : boundaryBetween(place.paragraph, other);
    }
    const last = runsOf(place.paragraph).pop();
    const end: Place =
      last === undefined
        ? place
        : {
            run: last,
            offset: last.textContent.length,
            paragraph: place.paragraph,
          };
    return takingBreak(end, trailing);
  }
  const step = function (run: Element, offset: number, by: number) {
    return odr.editing.characterOffset(run.textContent, offset, by);
  };
  if (direction < 0) {
    if (place.offset > 0) {
      return {
        start: {
          run: place.run,
          offset: step(place.run, place.offset, -1),
          paragraph: place.paragraph,
        },
        end: place,
      };
    }
    const lineBefore = objectBeside(place.run, -1);
    if (lineBefore !== null) {
      return takingBreak(place, lineBefore);
    }
    // a field takes no character, and the one beyond it is not the key's
    if (holdsField(besideOf(place.run, -1))) {
      return null;
    }
    const before = runBefore(place.run);
    if (before === null) {
      return null;
    }
    // at the start of a paragraph the boundary itself is what goes, so the
    // range takes no character with it
    if (before.paragraph !== place.paragraph) {
      return before.paragraph.hidden ? null : boundary(before, place);
    }
    return {
      start: {
        run: before.run,
        offset: step(before.run, before.run.textContent.length, -1),
        paragraph: before.paragraph,
      },
      end: place,
    };
  }
  if (place.offset < place.run.textContent.length) {
    return {
      start: place,
      end: {
        run: place.run,
        offset: step(place.run, place.offset, 1),
        paragraph: place.paragraph,
      },
    };
  }
  const lineAfter = objectBeside(place.run, 1);
  if (lineAfter !== null) {
    return takingBreak(place, lineAfter);
  }
  if (holdsField(besideOf(place.run, 1))) {
    return null;
  }
  const after = runAfter(place.run);
  if (after === null) {
    return null;
  }
  if (after.paragraph !== place.paragraph) {
    return boundary(place, after);
  }
  return {
    start: place,
    end: {
      run: after.run,
      offset: step(after.run, 0, 1),
      paragraph: after.paragraph,
    },
  };
}

// A composition cannot be cancelled, so the browser writes and the editor
// records each change after its `input`: an Android keyboard holds one open
// on the word under the caret for as long as the caret stays there.

// the runs the browser may write into, each with the text it held before
let unrecorded: WatchedRun[] = [];
let compositionGesture: number | null = null;
// between its start and its end the caret is the browser's: WebKit gives a
// composition up where a script moves it
let composing = false;
// where WebKit took composed text away to put the final text in
let committing: Commit | null = null;

/// Puts the caret into @p run, which holds no text. The browser keeps none in
/// an empty run and would write beside it; it takes the `<br>` away as it
/// writes.
function caretInEmpty(run: HTMLElement) {
  run.textContent = "";
  run.appendChild(document.createElement("br"));
  const range = document.createRange();
  range.setStart(run, 0);
  range.collapse(true);
  selectSource(range);
}

/// Gives the browser a run to write into where the caret's line is empty: no
/// operation can name text beside the runs.
function openRun() {
  const at = rangeOf({});
  if (!at || !isCollapsed(at)) {
    return;
  }
  const paragraph = at.start.paragraph;
  let run = at.start.run;
  if (
    paragraph.textContent !== "" ||
    paragraph.querySelector("img,br[data-odr-id]")
  ) {
    return;
  }
  if (run === null) {
    state.gesture += 1;
    run = perform(appendRun(paragraph, "")).run;
    // the first text goes with it in one undo
    compositionGesture = state.gesture;
  }
  caretInEmpty(run);
}

/// Takes what the selection covers past its first run, so the browser writes
/// over text of one run: over more it takes runs away, joins paragraphs and
/// writes beside the runs. Where that is refused the text goes to one end, as
/// a composition cannot be cancelled.
function narrowToRun() {
  const at = rangeOf({});
  if (
    !at ||
    (at.lineBreak === undefined &&
      at.boundary !== true &&
      at.start.run === at.end.run &&
      at.start.paragraph === at.end.paragraph)
  ) {
    return;
  }
  const run = at.lineBreak === undefined ? at.start.run : null;
  const kept = run === null ? "" : run.textContent.slice(at.start.offset);
  state.gesture += 1;
  const outside = outOfScope(at);
  const caret = outside ? null : replaceRange(at, kept);
  if (caret === null) {
    refuse(null, outside ? "outOfScope" : "range", at);
    restore(at.start.run === null ? at.end : at.start);
    return;
  }
  // the first text goes with it in one undo
  compositionGesture = state.gesture;
  restore(caret);
  if (kept !== "") {
    const range = document.createRange();
    range.setStart(...pointIn(at.start as RunPlace));
    range.setEnd(...pointIn(caret as RunPlace));
    selectSource(range);
  }
}

function beginComposition() {
  const view = viewAdapter();
  if (!view) {
    if (composing) return true;
    withView(() => {
      narrowToRun();
      openRun();
    });
    return true;
  }
  if (view.isComposing()) return true;
  const at = rangeOf({});
  if (!at || outOfScope(at)) {
    refuse(null, at ? "outOfScope" : "range", at);
    return false;
  }
  let caret = null as Place | null;
  if (!isCollapsed(at) || at.start.run === null) {
    const run =
      at.lineBreak === undefined && at.boundary !== true ? at.start.run : null;
    const from = at.start.offset;
    const until = run === at.end.run ? at.end.offset : undefined;
    const kept = run === null ? "" : run.textContent.slice(from, until);
    withView(() => {
      state.gesture += 1;
      compositionGesture = state.gesture;
      // the browser writes over what is left selected, in its run
      caret = replaceRange(at, kept);
      if (caret && caret.run === null) {
        const inserted = perform(appendRun(caret.paragraph, ""));
        caret = { ...caret, run: inserted.run } as RunPlace;
      }
      if (caret) restore(caret);
    });
    if (!caret) {
      compositionGesture = null;
      refuse(null, "range", at);
      return false;
    }
    const to = from + kept.length;
    if (kept !== "" && !view.selectInFragment(run!, from, to)) {
      // it lies on two pages
      withView(() => {
        const end: Place = {
          run: run!,
          offset: to,
          paragraph: at.start.paragraph,
        };
        caret = replaceRange({ start: at.start, end }, "");
        restore(caret!);
      });
    }
  }
  if (view.compositionStart()) return true;
  // A native caret may sit beside a run, at the paragraph's edge.
  const place = caret || at.start;
  if (place.run === null) return false;
  const selection = view.capture();
  const point = {
    element: place.run,
    offset: place.offset,
    affinity: (selection && selection.focus!.affinity) || undefined,
  };
  view.restore({ anchor: point, focus: point });
  return view.compositionStart();
}

function abortComposition(event: Event) {
  if (event.cancelable) event.preventDefault();
  event.stopImmediatePropagation();
  root.blur();
}

export function finishComposition() {
  const view = viewAdapter();
  if (!view || !view.isComposing()) return;
  root.blur();
  // Some keyboards omit compositionend when the editable host loses focus.
  if (view.isComposing()) {
    view.compositionSync();
    recordWritten();
    view.compositionEnd();
    compositionGesture = null;
  }
}

function watch(run: HTMLElement) {
  for (let i = 0; i < unrecorded.length; ++i) {
    if (unrecorded[i].run === run) {
      return;
    }
  }
  // WebKit takes a paragraph away with its last text
  const places: NodePlace[] = [];
  for (let node: Node = run; node !== root; node = node.parentNode!) {
    places.unshift({
      node,
      parent: node.parentNode!,
      next: node.nextSibling,
    });
  }
  unrecorded.push({
    run,
    paragraph: paragraphOf(run)!,
    places,
    before: run.textContent,
    // the first one's is what undo goes back to
    selection: unrecorded.length
      ? null
      : ((viewAdapter() || plainView) as SelectionView).capture(),
  });
}

/// All runs of the paragraph: beside an empty run the browser writes into the
/// next one that holds text.
function watchSelection() {
  const at = rangeOf({});
  if (at) {
    runsOf(at.start.paragraph).forEach(watch);
    runsOf(at.end.paragraph).forEach(watch);
  }
}

/// The browser takes a run away with the last of its text. The file keeps it,
/// and so does the page, for what is typed next.
function putRunBack(entry: WatchedRun) {
  // a paragraph goes too only where WebKit takes composed text away
  if (committing === null && !entry.paragraph.isConnected) {
    return;
  }
  // it may have gone with its text still in it, and a `<br>` in its place
  entry.run.textContent = "";
  entry.places.forEach((place) => {
    if (place.node.parentNode !== place.parent) {
      const next = place.next;
      place.parent.insertBefore(
        place.node,
        next !== null && next.parentNode === place.parent ? next : null,
      );
    }
  });
  const paragraph = entry.paragraph;
  Array.from(paragraph.childNodes)
    .filter(isLineBox)
    .forEach((box) => {
      box.remove();
    });
  refreshLineBox(paragraph);
}

/// Puts the final text where the composed was, which WebKit may have taken
/// away with its run; under a view the source still holds it. One undo takes
/// both.
function commitComposition(text: string) {
  const at = committing!;
  const view = viewAdapter();
  committing = null;
  state.gesture = at.gesture;
  withView(() => {
    restore(
      replaceRange({ start: at.start, end: view ? at.end : at.start }, text)!,
    );
  });
  if (view) {
    view.compositionEnd(true);
    compositionGesture = null;
  }
}

/// One step for what the browser wrote into the watched runs.
export function recordWritten() {
  const before = unrecorded.length ? unrecorded[0].selection : null;
  const changes: RunChange[] = [];
  let first = null as HTMLElement | null;
  // the last first, as each goes ahead of what followed it
  unrecorded
    .slice()
    .reverse()
    .forEach((entry) => {
      if (!entry.run.isConnected) {
        putRunBack(entry);
        first = entry.run;
      }
    });
  if (
    first !== null &&
    first.isConnected &&
    paragraphOf(first)!.textContent === ""
  ) {
    caretInEmpty(first);
  }
  for (let i = 0; i < unrecorded.length; ++i) {
    const entry = unrecorded[i];
    const after = entry.run.textContent;
    if (after === entry.before) {
      continue;
    }
    if (!entry.run.isConnected) {
      odr.onError!(
        odr.errorCodes.unnameableEdit,
        "an edit landed where no operation can name it",
      );
      continue;
    }
    changes.push({ run: entry.run, before: entry.before, after });
  }
  unrecorded = [];
  if (changes.length === 0) {
    return;
  }
  if (compositionGesture === null) state.gesture += 1;
  else state.gesture = compositionGesture;
  record({
    selectionBefore: before,
    selectionAfter: viewAdapter() ? odr.documentView!.capture() : null,
    ops: changes.reduce<Op[]>(
      (ops, change) =>
        ops.concat(textOps(idOf(change.run), change.before, change.after)),
      [],
    ),
    apply() {
      changes.forEach((change) => {
        change.run.textContent = change.after;
      });
    },
    revert() {
      changes.forEach((change) => {
        change.run.textContent = change.before;
      });
    },
  });
  if (!viewAdapter()) compositionGesture = null;
}

function onCompositionStart(event: Event) {
  composing = false;
  committing = null;
  state.composedMark = null;
  if (odr.editing.isEnabled()) {
    const mark = pendingApplies(rangeOf({})) ? state.pending : null;
    if (!beginComposition()) {
      abortComposition(event);
      return;
    }
    composing = true;
    watchSelection();
    const at = mark === null ? null : rangeOf({});
    if (at !== null && at.start.run !== null) {
      state.composedMark = { mark: mark!, start: at.start };
      dropPending();
    }
  }
}

function onInput(event: Event) {
  if (odr.editing.isEnabled()) {
    const view = viewAdapter();
    // the view may have lost the run, and the final text is to come
    if (view && committing) return;
    if (view) view.compositionSync();
    withView(recordWritten);
    if (view && !(event as InputEvent).isComposing) {
      view.compositionEnd();
      compositionGesture = null;
    }
  }
}

// for a browser that writes a composition without an `input` for it
function onCompositionEnd() {
  composing = false;
  if (odr.editing.isEnabled()) {
    const view = viewAdapter();
    // taken away, and nothing put in
    if (view && committing) commitComposition("");
    if (view) view.compositionSync();
    withView(recordWritten);
    if (view) view.compositionEnd();
    compositionGesture = null;
    markComposed();
  }
  committing = null;
}

/// Puts the mark that waited for the composed text on it, as one undo with
/// the text.
function markComposed() {
  const composed = state.composedMark;
  state.composedMark = null;
  const at = composed === null ? null : rangeOf({});
  if (
    at === null ||
    !isCollapsed(at) ||
    at.start.run !== composed!.start.run ||
    at.start.offset <= composed!.start.offset ||
    odr.editing.scope() === "paragraph"
  ) {
    return;
  }
  // a save may have emptied the log since
  state.gesture =
    done.length > 0 ? done[done.length - 1].gesture! : state.gesture + 1;
  withView(() => {
    const marked = markRange(
      { start: composed!.start, end: at.start },
      composed!.mark,
    );
    if (marked !== null) {
      restore(marked.end);
    }
  });
}

function onBeforeInput(event: InputEvent) {
  if (!event.cancelable || /Composition/.test(event.inputType)) {
    beforeInput(event);
    return;
  }
  withView(() => {
    beforeInput(event);
  });
  if (event.defaultPrevented) {
    revealCaret();
  }
}

/// Scrolls as far as the caret needs: the browser does so only for text it
/// writes itself. A selection may end far from what the reader looks at.
function revealCaret() {
  const selection = window.getSelection()!;
  if (!selection.isCollapsed || selection.rangeCount === 0) {
    return;
  }
  const caret = document.createRange();
  caret.setStart(selection.focusNode!, selection.focusOffset);
  const node = caret.startContainer;
  // an empty line has no rect of its own
  const measured =
    caret.getClientRects().length > 0
      ? caret
      : node.nodeType === 1
        ? (node as Element)
        : node.parentElement!;
  const rect = odr.getViewportRect
    ? odr.getViewportRect(measured)!
    : measured.getBoundingClientRect();
  // an on-screen keyboard shrinks only the visual viewport
  const shown = window.visualViewport;
  const top = shown ? shown.offsetTop : 0;
  const left = shown ? shown.offsetLeft : 0;
  const bottom = top + (shown ? shown.height : window.innerHeight);
  const right = left + (shown ? shown.width : window.innerWidth);
  const x = past(rect.left, rect.right, left, right);
  const y = past(rect.top, rect.bottom, top, bottom);
  if (x !== 0 || y !== 0) {
    window.scrollBy({ left: x, top: y, behavior: "instant" });
  }
}

/// How far @p from to @p to lies outside @p start to @p end, signed.
function past(from: number, to: number, start: number, end: number) {
  return from < start ? from - start : Math.max(0, to - end);
}

function beforeInput(event: InputEvent) {
  // what the browser wrote before this is a gesture of its own
  recordWritten();
  state.gesture += 1;
  const type = event.inputType;
  const at = rangeOf(event);

  if (!odr.editing.isEnabled()) {
    refuse(event, "readOnly", at);
    return;
  }

  if (type === "historyUndo" || type === "historyRedo") {
    event.preventDefault();
    if (type === "historyUndo") {
      odr.editing.undo();
    } else {
      odr.editing.redo();
    }
    return;
  }

  // the browser writes these itself, and the `input` after it is recorded;
  // WebKit may let a composition be cancelled, but it is not an edit we own
  if (!event.cancelable || /Composition/.test(type)) {
    if (!beginComposition()) {
      abortComposition(event);
      return;
    }
    if (type === "insertFromComposition" && committing && event.cancelable) {
      event.preventDefault();
      commitComposition(odr.editing.insertedText(event));
      return;
    }
    watchSelection();
    if (
      type === "deleteCompositionText" &&
      at !== null &&
      at.end.run !== null
    ) {
      // a view keeps one gesture for all of a composition
      if (compositionGesture === null) compositionGesture = state.gesture;
      committing = {
        // the start may be stated as the end of the run before
        start:
          at.start.run === at.end.run
            ? at.start
            : { run: at.end.run, offset: 0, paragraph: at.end.paragraph },
        end: at.end,
        gesture: compositionGesture,
      };
    }
    return;
  }

  // a selected object goes with a delete and takes no text; alone in its
  // paragraph it has no run to name it by
  const alone =
    at === null ||
    (at.lineBreak === undefined &&
      at.boundary !== true &&
      at.start.run === null &&
      samePlace(at.start, at.end));
  const whole = alone ? selectedWhole() : null;
  if (at === null || whole !== null) {
    if (whole !== null) {
      event.preventDefault();
      if (/^delete/.test(type)) {
        removeWhole(whole);
      }
      return;
    }
    refuse(event, "range", at);
    return;
  }

  if (type === "insertParagraph") {
    if (odr.editing.scope() === "paragraph") {
      refuse(event, "outOfScope", at);
      return;
    }
    // Enter in an empty item ends the list there, as Word does
    if (isCollapsed(at) && isBare(at.start.paragraph)) {
      event.preventDefault();
      const paragraph = at.start.paragraph;
      // a nested one goes a level higher first
      if (listOf(paragraph)!.level > 0) {
        shiftLevels([paragraph], -1, at);
        return;
      }
      perform(setParagraphList(paragraph, null));
      restore({ paragraph, run: null, offset: 0 });
      return;
    }
    const split = splitAt(at);
    if (split === null) {
      refuse(event, "range", at);
      return;
    }
    event.preventDefault();
    restore(split);
    return;
  }

  if (type === "insertLineBreak") {
    if (outOfScope(at)) {
      refuse(event, "outOfScope", at);
      return;
    }
    const broken = breakLineAt(at);
    if (broken === null) {
      refuse(event, "range", at);
      return;
    }
    event.preventDefault();
    restore(broken);
    return;
  }

  if (type === "insertFromPaste") {
    const pasted = event.dataTransfer
      ? event.dataTransfer.getData("text/plain")
      : null;
    if (pasted === null) {
      refuse(event, "unsupportedEdit", at);
      return;
    }
    // several lines open paragraphs
    if (
      outOfScope(at) ||
      (odr.editing.scope() === "paragraph" && /[\r\n]/.test(pasted))
    ) {
      refuse(event, "outOfScope", at);
      return;
    }
    if (!paste(at, pasted)) {
      refuse(event, "range", at);
      return;
    }
    event.preventDefault();
    return;
  }

  const property = toggling[type];
  if (property !== undefined) {
    // the browser's own mark is never taken
    event.preventDefault();
    // a chord is the shortcuts class, and a host may keep it
    if (!odr.takesKeys("shortcuts")) {
      return;
    }
    // The host draws no button for a key, so it cannot offer less here.
    // The chord keeps the gate `format` no longer carries.
    if (odr.editing.scope() === "paragraph") {
      refuse(event, "outOfScope", at);
      return;
    }
    toggle(property, at);
    return;
  }

  const alignment = aligning[type];
  if (alignment !== undefined) {
    event.preventDefault();
    if (!odr.takesKeys("shortcuts")) {
      return;
    }
    if (odr.editing.scope() === "paragraph") {
      refuse(event, "outOfScope", at);
      return;
    }
    format({ align: alignment }, at);
    return;
  }

  const text = replacing[type];
  if (text === undefined) {
    refuse(event, "unsupportedEdit", at);
    return;
  }

  // Backspace at the start of an item takes its marker away first
  const opening = at.start.paragraph;
  if (
    type === "deleteContentBackward" &&
    isCollapsed(at) &&
    opening !== null &&
    listOf(opening) !== null &&
    (at.start.run === null ||
      (at.start.offset === 0 &&
        runsOf(opening)[0] === at.start.run &&
        !holdsContent(gapOf(opening, null, at.start.run))))
  ) {
    event.preventDefault();
    perform(setParagraphList(opening, null));
    restore(at.start);
    return;
  }

  const covering =
    extending[type] === undefined ? at : extendForDelete(at, extending[type]);
  if (covering === null) {
    // nothing to take: the key does nothing rather than being refused
    event.preventDefault();
    return;
  }
  // a delete at a paragraph's start reaches into the one before it
  if (outOfScope(covering)) {
    refuse(event, "outOfScope", at);
    return;
  }

  const caret = typeOver(covering, text(event), at);
  if (caret === null) {
    refuse(event, "range", at);
    return;
  }
  event.preventDefault();
  restore((type === "insertText" && listShortcut(caret)) || caret);
}

/// Writes @p typed over @p covering, in the style marked at @p at for the
/// next character; the caret after it, null where the range refuses it.
export function typeOver(
  covering: Span,
  typed: string,
  at: Span,
): Place | null {
  const caret = replaceRange(covering, typed);
  if (caret === null || typed === "" || !pendingApplies(at)) {
    return caret;
  }
  // the gate may have narrowed since the mark was set
  if (odr.editing.scope() === "paragraph") {
    dropPending();
    return caret;
  }
  return applyPending(caret, typed);
}

// a marker that a space typed after it, at a paragraph's start, makes a list
const listMarkers: Record<string, ListType> = {
  "-": "unordered",
  "*": "unordered",
  "1.": "ordered",
  "1)": "ordered",
};

/// Makes the paragraph a list item where @p caret follows a marker and the
/// space just typed after it, as markdown and Word do, and answers the
/// caret then; null where it does not. Undo brings the marker back.
function listShortcut(caret: Place): Place | null {
  const paragraph = caret.paragraph;
  if (
    caret.run === null ||
    listOf(paragraph) !== null ||
    runsOf(paragraph)[0] !== caret.run ||
    !odr.takesKeys("shortcuts") ||
    !offers("data-odr-formats", "list") ||
    odr.editing.scope() === "paragraph"
  ) {
    return null;
  }
  const typed = caret.run.textContent.slice(0, caret.offset);
  const type = listMarkers[typed.slice(0, -1)];
  const at = { start: caret, end: caret };
  const first = done.length;
  if (
    typed.slice(-1) !== " " ||
    type === undefined ||
    listTargets([paragraph], { list: type }, at) === null ||
    !format({ list: type }, at)
  ) {
    return null;
  }
  // in the gesture `format` opened, so one undo takes both back
  done[first].caretBefore = caret;
  const marker = { run: caret.run, offset: 0, paragraph };
  return replaceRange({ start: marker, end: caret }, "");
}

/// A paste is its lines: the first replaces the selection, each one after
/// it opens a paragraph.
function paste(at: Span, pasted: string) {
  const lines = pasted.split(/\r\n|\r|\n/);
  // refused before anything changes
  if (
    lines.length > 1 &&
    ((lines[0] === "" && followsField(at.start)) ||
      // the first split puts the field at the head of the next line
      (lines.slice(1, -1).indexOf("") !== -1 && precedesField(at.end)))
  ) {
    return false;
  }
  let caret = replaceRange(at, lines[0]);
  if (caret === null) {
    return false;
  }
  for (let i = 1; i < lines.length; ++i) {
    caret = splitAt({ start: caret, end: caret });
    if (caret !== null && lines[i] !== "") {
      caret = replaceRange({ start: caret, end: caret }, lines[i]);
    }
    if (caret === null) {
      // the lines before this one stand; a host replays onto a fresh decode
      return false;
    }
  }
  restore(caret);
  return true;
}

export function listenToInput() {
  if (odr.documentView) odr.documentView.finishComposition = finishComposition;
  root.addEventListener("compositionstart", onCompositionStart);
  root.addEventListener("input", onInput);
  root.addEventListener("compositionend", onCompositionEnd);
  root.addEventListener("beforeinput", onBeforeInput);
}
