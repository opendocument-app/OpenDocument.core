// What the browser writes itself, a composition above all.
//
// A composition cannot be cancelled, so the browser writes and the editor
// records each change after its `input`: an Android keyboard holds one open
// on the word under the caret for as long as the caret stays there.

import { odr } from "../odr.ts";
import type { Op } from "../odr.ts";
import { isCollapsed, pointIn, rangeOf } from "./caret.ts";
import type { Place, RunPlace, Span } from "./caret.ts";
import type { TextChange } from "./coalesce.ts";
import { replaceRange, restore } from "./edits.ts";
import { done, perform, record } from "./history.ts";
import { dropPending, markRange, pendingApplies } from "./marks.ts";
import {
  idOf,
  isLineBox,
  outOfScope,
  paragraphOf,
  plainView,
  refreshLineBox,
  refuse,
  root,
  runsOf,
  selectSource,
  viewAdapter,
  withView,
} from "./model.ts";
import type { SelectionView, StepSelection } from "./model.ts";
import { state } from "./state.ts";
import { appendRun, textOps } from "./steps.ts";
import type { NodePlace } from "./steps.ts";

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

export function onCompositionStart(event: Event) {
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

export function onInput(event: Event) {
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
export function onCompositionEnd() {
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

/// Takes the `beforeinput` @p event at @p at of what the browser writes itself;
/// the `input` after it is recorded.
export function beforeComposed(event: InputEvent, at: Span | null) {
  const type = event.inputType;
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
  if (type === "deleteCompositionText" && at !== null && at.end.run !== null) {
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
}
