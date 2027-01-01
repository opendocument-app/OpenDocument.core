// What the browser writes itself, a composition above all.
//
// A composition cannot be cancelled, so the browser writes and the editor
// records each change after its `input`: an Android keyboard holds one open
// on the word under the caret for as long as the caret stays there.

import { elementOf } from "../dom.ts";
import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import {
  besideText,
  caretSpan,
  gapOf,
  holdsField,
  isCollapsed,
  openingAt,
  type Opening,
  placeOf,
  pointIn,
  startOf,
} from "./caret.ts";
import type { TextChange } from "./coalesce.ts";
import {
  idOf,
  isLineBox,
  paragraphOf,
  refreshLineBox,
  runOf,
  runsOf,
} from "./model.ts";
import type { Place, RunPlace, Span } from "./model.ts";
import type { StepSelection } from "./step-selection.ts";
import type { NodePlace } from "./steps.ts";
import type { TextStyle } from "./styles.ts";
import { Part, type Stop } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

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

/// An element changed for as long as a composition lasts, and for a link that
/// lost its target what it stated.
interface Held {
  element: HTMLElement;
  href: string | null;
  style: string | null;
}

// another's edit waits no longer than this after the last key: an Android
// keyboard may hold a composition open for good
const PATIENCE = 5000;

/// Whether @p op leaves every run where it is.
function keepsRuns(op: Op) {
  return /^(insert(Text|Run|LineBreak|Paragraph)|set(Text|Paragraph)Style)$/.test(
    op.op,
  );
}

export class Composition extends Part<DocumentEditor> {
  private get edits() {
    return this.owner.edits;
  }

  private get model() {
    return this.owner.model;
  }

  // the runs the browser may write into, each with the text it held before
  private unrecorded: WatchedRun[] = [];
  private compositionGesture: number | null = null;

  // between its start and its end the caret is the browser's: WebKit gives a
  // composition up where a script moves it
  private composing = false;

  // what waits for the end of the composition, and since when it may not
  private waiting: (() => void) | null = null;
  private patience: Stop | null = null;

  // where WebKit took composed text away to put the final text in
  private committing: Commit | null = null;

  private held: Held[] = [];

  /// The pending mark for composed text and where that starts, or null.
  composedMark: { mark: TextStyle; start: RunPlace } | null = null;

  /// Puts the caret into @p run, which holds no text. The browser keeps none in
  /// an empty run and would write beside it; it takes the `<br>` away as it
  /// writes.
  private caretInEmpty(run: HTMLElement) {
    run.textContent = "";
    run.appendChild(document.createElement("br"));
    const range = document.createRange();
    range.setStart(run, 0);
    range.collapse(true);
    this.model.selectSource(range);
  }

  /// The caret as a point in the document's own elements, null for none.
  private caretPoint() {
    const selection = this.context.selection();
    if (selection === null || selection.rangeCount === 0) {
      return null;
    }
    const range = selection.getRangeAt(0);
    const view = this.model.viewAdapter();
    return view ? (view.caretBeside(range) ?? view.inputRange(range)) : range;
  }

  /// What the selection covers. A caret a view shows beside the runs is taken
  /// from there, as offsets do not tell the sides of a picture apart.
  private covered(): Span | null {
    const selection = this.context.selection();
    const beside = selection?.rangeCount
      ? this.model.viewAdapter()?.caretBeside(selection.getRangeAt(0))
      : null;
    if (!beside) {
      return this.owner.caret.spanOf({});
    }
    const place = placeOf(beside.startContainer, beside.startOffset, "start");
    return place === null ? null : caretSpan(place);
  }

  /// Puts an empty run into @p home at @p opening, null for its end.
  private putRun(home: HTMLElement, opening: Opening | null): RunPlace {
    const run = this.edits.openRun(
      {
        run: null,
        offset: 0,
        paragraph: home,
        after: opening === null || opening.last ? undefined : opening.after,
      },
      "",
    );
    return startOf(run);
  }

  /// The paragraph and the place in it of a caret that no run takes, as between
  /// two line breaks. Null where an operation cannot put text exactly there.
  private gap() {
    const point = this.caretPoint();
    const home = paragraphOf(point?.startContainer);
    if (point === null || !point.collapsed || home === null) {
      return null;
    }
    const opening = openingAt(point.startContainer, point.startOffset, home);
    return opening.exact &&
      !holdsField(gapOf(home, null, null)) &&
      // a log of that scope holds no paragraph operation
      (opening.last || this.api.editing.scope() !== "paragraph")
      ? { home, opening }
      : null;
  }

  /// The selection, or the caret where no run takes it.
  selected(): Span | null {
    const at = this.owner.caret.spanOf({});
    const gap = at === null ? this.gap() : null;
    return gap === null
      ? at
      : caretSpan({
          run: null,
          offset: 0,
          paragraph: gap.home,
          after: gap.opening.after,
        });
  }

  /// Where the host inserts: the selection, or the last one's end where a
  /// control of the host took the selection away.
  insertSpan(): Span | null {
    return this.context.selection()?.rangeCount
      ? this.selected()
      : this.owner.caret.lastSpan();
  }

  /// A run for a key at a caret that no run takes, null where there can be
  /// none. A mark that waits there goes along.
  runAtCaret(): RunPlace | null {
    const gap = this.gap();
    if (gap === null) {
      return null;
    }
    const marks = this.owner.marks;
    const mark = marks.pendingApplies(this.selected()) ? marks.pending : null;
    const place = this.putRun(gap.home, gap.opening);
    if (mark !== null) {
      marks.setPending(mark, place);
    }
    return place;
  }

  /// Makes a run at the caret, or at the end of @p paragraph where that is
  /// given.
  private makeRun(paragraph: HTMLElement | null): RunPlace | null {
    const point = paragraph === null ? this.caretPoint() : null;
    const home = paragraph ?? paragraphOf(point?.startContainer);
    if (home === null) {
      return null;
    }
    const opening =
      point === null
        ? null
        : openingAt(point.startContainer, point.startOffset, home);
    // the text goes with it in one undo
    this.compositionGesture ??= this.owner.history.gesture + 1;
    this.owner.history.gesture = this.compositionGesture;
    const split = opening !== null && !opening.last;
    // a log of that scope holds no paragraph operation
    const refused = split && this.api.editing.scope() === "paragraph";
    if (refused) {
      this.model.refuse("outOfScope", null);
    }
    if (split && !refused && !opening.exact) {
      this.model.refuse("range", null);
    }
    return this.putRun(home, refused ? null : opening);
  }

  /// Gives the browser a run to write into where the caret stands in none: no
  /// operation can name text beside the runs.
  private openRun() {
    const at = this.owner.caret.spanOf({});
    if (at !== null && !isCollapsed(at)) {
      return;
    }
    const place = at?.start.run ? at.start : this.makeRun(null);
    if (place === null) {
      return;
    }
    if (place.run!.textContent === "") {
      if (!besideText(place.run!)) {
        this.caretInEmpty(place.run!);
      }
    } else if (runOf(this.caretPoint()!.startContainer) === null) {
      this.edits.restore(place);
    }
  }

  /// Keeps the browser in the run the caret is in, for as long as it composes:
  /// at an edge of the run it would write into what stands beside it, and at
  /// an edge of a link past the link.
  private holdBeside() {
    const node = this.context.selection()?.anchorNode;
    const element = elementOf(node);
    const run = element?.closest("x-s[data-odr-id],x-s[data-odr-source-id]");
    const paragraph = run?.closest("x-p");
    if (this.held.length > 0 || !run || !paragraph) {
      return;
    }
    // a view records only what goes into the one run
    const others =
      this.model.viewAdapter() === null &&
      ((element: Element) =>
        element.matches("x-s") &&
        (runOf(element) === element ||
          element.querySelector("x-s[data-odr-id]") !== null));
    const walk = (parent: Element) => {
      for (const each of Array.from(parent.children)) {
        const child = each as HTMLElement;
        if (child === run) {
          continue;
        }
        const around: boolean = child.contains(run);
        if (around && child.matches("a[href]")) {
          this.holdLink(child);
        }
        if (around || (others && others(child))) {
          walk(child);
        } else if (!/^W?BR$/.test(child.nodeName)) {
          if (child.childNodes.length === 0 && child.matches("x-s")) {
            // the browser finds a caret in an empty one even so
            child.style.setProperty("display", "none");
          } else {
            child.style.setProperty("-webkit-user-modify", "read-only");
          }
          this.held.push({ element: child, href: null, style: null });
        }
      }
    };
    walk(paragraph);
  }

  private holdLink(link: HTMLElement) {
    this.held.push({
      element: link,
      href: link.getAttribute("href"),
      style: link.getAttribute("style"),
    });
    const shown = window.getComputedStyle(link);
    const color = shown.color;
    const line = shown.textDecorationLine;
    link.removeAttribute("href");
    link.style.color = color;
    link.style.textDecorationLine = line;
  }

  /// Puts the page back as it was, which another edit has to find: it would
  /// copy a link without its target.
  release() {
    this.held.forEach((held) => {
      const style = held.element.style;
      if (held.href !== null) {
        held.element.setAttribute("href", held.href);
        style.cssText = held.style ?? "";
        // read first: Chrome else writes an empty one later
        if (held.element.getAttribute("style") === "") {
          held.element.removeAttribute("style");
        }
        return;
      }
      style.removeProperty("-webkit-user-modify");
      if (held.element.matches("x-s:empty")) {
        style.removeProperty("display");
      }
      if (style.length === 0) {
        held.element.removeAttribute("style");
      }
    });
    this.held = [];
  }

  /// Takes what the selection covers past its first run, so the browser writes
  /// over text of one run: over more it takes runs away, joins paragraphs and
  /// writes beside the runs. Where that is refused the text goes to one end, as
  /// a composition cannot be cancelled.
  private narrowToRun() {
    const at = this.owner.caret.spanOf({});
    if (
      !at ||
      (at.object === undefined &&
        at.boundary !== true &&
        at.start.run === at.end.run &&
        at.start.paragraph === at.end.paragraph)
    ) {
      return;
    }
    const run = at.object === undefined ? at.start.run : null;
    const kept = run === null ? "" : run.textContent.slice(at.start.offset);
    const gesture = this.owner.history.beginGesture();
    const outside = this.model.outOfScope(at);
    const caret = outside ? null : this.edits.replaceRange(at, kept);
    if (caret === null) {
      this.model.refuse(outside ? "outOfScope" : "range", at);
      this.edits.restore(at.start.run === null ? at.end : at.start);
      return;
    }
    // the first text goes with it in one undo
    this.compositionGesture = gesture;
    this.edits.restore(caret);
    if (kept !== "") {
      const range = document.createRange();
      range.setStart(...pointIn(at.start as RunPlace));
      range.setEnd(...pointIn(caret as RunPlace));
      this.model.selectSource(range);
    }
  }

  private beginComposition() {
    const view = this.model.viewAdapter();
    if (!view) {
      if (this.composing) {
        // another edit may have released it
        this.holdBeside();
        return true;
      }
      this.owner.history.withView(() => {
        this.narrowToRun();
        this.openRun();
      });
      this.holdBeside();
      return true;
    }
    if (view.isComposing()) {
      return true;
    }
    const at = this.covered();
    if (!at && this.caretPoint()?.collapsed) {
      const opened = this.owner.history.withView(() => {
        const place = this.makeRun(null);
        if (place !== null) {
          this.edits.restore(place);
        }
        return place;
      });
      if (opened !== null) {
        return this.composeIn(opened);
      }
    }
    if (!at || this.model.outOfScope(at)) {
      this.model.refuse(at ? "outOfScope" : "range", at);
      return false;
    }
    let caret = null as Place | null;
    if (!isCollapsed(at) || at.start.run === null) {
      const run =
        at.object === undefined && at.boundary !== true ? at.start.run : null;
      const from = at.start.offset;
      const until = run === at.end.run ? at.end.offset : undefined;
      const kept = run === null ? "" : run.textContent.slice(from, until);
      this.owner.history.withView(() => {
        this.compositionGesture = this.owner.history.beginGesture();
        // the browser writes over what is left selected, in its run
        caret = this.edits.replaceRange(at, kept);
        if (caret?.run === null) {
          caret = this.makeRun(isCollapsed(at) ? null : caret.paragraph);
        }
        if (caret) {
          this.edits.restore(caret);
        }
      });
      if (!caret) {
        this.compositionGesture = null;
        this.model.refuse("range", at);
        return false;
      }
      const to = from + kept.length;
      if (kept !== "" && !view.selectInFragment(run!, from, to)) {
        // it lies on two pages
        this.owner.history.withView(() => {
          const end: Place = {
            run: run!,
            offset: to,
            paragraph: at.start.paragraph,
          };
          caret = this.edits.replaceRange({ start: at.start, end }, "");
          this.edits.restore(caret!);
        });
      }
    }
    return this.composeIn(caret ?? at.start);
  }

  /// Has the view compose at @p place, where the selection is.
  private composeIn(place: Place) {
    const view = this.model.viewAdapter()!;
    if (view.compositionStart()) {
      this.holdBeside();
      return true;
    }
    // A native caret may sit beside a run, at the paragraph's edge.
    if (place.run === null) {
      return false;
    }
    const selection = view.capture();
    const point = {
      element: place.run,
      offset: place.offset,
      affinity: selection?.focus!.affinity || undefined,
    };
    view.restore({ anchor: point, focus: point });
    const started = view.compositionStart();
    if (started) {
      this.holdBeside();
    }
    return started;
  }

  private abortComposition(event: Event) {
    if (event.cancelable) {
      event.preventDefault();
    }
    event.stopImmediatePropagation();
    this.model.root.blur();
  }

  readonly finishComposition = () => {
    const view = this.model.viewAdapter();
    if (!view?.isComposing()) {
      this.release();
      return;
    }
    this.model.root.blur();
    // Some keyboards omit compositionend when the editable host loses focus.
    if (view.isComposing()) {
      view.compositionSync();
      this.recordWritten();
      view.compositionEnd();
      this.compositionGesture = null;
    }
    this.release();
  };

  /// Runs @p gesture as an edit of its own, after what a composition wrote.
  apart<T>(gesture: () => T): T {
    this.finishComposition();
    return this.owner.history.withView(() => {
      this.recordWritten();
      return gesture();
    });
  }

  private readonly watch = (run: HTMLElement) => {
    if (this.unrecorded.some((each) => each.run === run)) {
      return;
    }
    // WebKit takes a paragraph away with its last text
    const places: NodePlace[] = [];
    for (
      let node: Node = run;
      node !== this.model.root;
      node = node.parentNode!
    ) {
      places.unshift({
        node,
        parent: node.parentNode!,
        next: node.nextSibling,
      });
    }
    this.unrecorded.push({
      run,
      paragraph: paragraphOf(run)!,
      places,
      before: run.textContent,
      // the first one's is what undo goes back to
      selection: this.unrecorded.length
        ? null
        : this.owner.stepSelections.view().capture(),
    });
  };

  /// All runs of the paragraph: beside an empty run the browser writes into the
  /// next one that holds text.
  private watchSelection() {
    const at = this.owner.caret.spanOf({});
    if (at) {
      runsOf(at.start.paragraph).forEach(this.watch);
      runsOf(at.end.paragraph).forEach(this.watch);
    }
  }

  /// The browser takes a run away with the last of its text. The file keeps it,
  /// and so does the page, for what is typed next.
  private putRunBack(entry: WatchedRun) {
    // a paragraph goes too only where WebKit takes composed text away
    if (this.committing === null && !entry.paragraph.isConnected) {
      return;
    }
    // it may have gone with its text still in it, and a `<br>` in its place
    entry.run.textContent = "";
    entry.places.forEach((place) => {
      if (place.node.parentNode !== place.parent) {
        const next = place.next;
        place.parent.insertBefore(
          place.node,
          next?.parentNode === place.parent ? next : null,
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
  private commitComposition(text: string) {
    const at = this.committing!;
    const view = this.model.viewAdapter();
    this.committing = null;
    this.owner.history.gesture = at.gesture;
    this.owner.history.withView(() => {
      this.edits.restore(
        this.edits.replaceRange(
          { start: at.start, end: view ? at.end : at.start },
          text,
        )!,
      );
    });
    if (view) {
      view.compositionEnd(true);
      this.compositionGesture = null;
    }
  }

  /// One step for what the browser wrote into the watched runs.
  readonly recordWritten = () => {
    const before = this.unrecorded.length ? this.unrecorded[0].selection : null;
    const changes: RunChange[] = [];
    let first = null as HTMLElement | null;
    // the last first, as each goes ahead of what followed it
    this.unrecorded
      .slice()
      .reverse()
      .forEach((entry) => {
        if (!entry.run.isConnected) {
          this.putRunBack(entry);
          first = entry.run;
        }
      });
    if (
      first !== null &&
      first.isConnected &&
      paragraphOf(first)!.textContent === ""
    ) {
      this.caretInEmpty(first);
    }
    for (const entry of this.unrecorded) {
      const after = entry.run.textContent;
      if (after !== "") {
        // Chrome leaves it where more follows on the line
        Array.from(entry.run.childNodes)
          .filter(isLineBox)
          .forEach((box) => {
            box.remove();
          });
      }
      if (after === entry.before) {
        continue;
      }
      if (!entry.run.isConnected) {
        this.context.emit(
          "onError",
          this.api.errorCodes.unnameableEdit,
          "an edit landed where no operation can name it",
        );
        continue;
      }
      changes.push({ run: entry.run, before: entry.before, after });
    }
    this.unrecorded = [];
    if (changes.length === 0) {
      return;
    }
    this.compositionGesture ??= this.owner.history.gesture + 1;
    this.owner.history.gesture = this.compositionGesture;
    this.owner.history.record({
      selectionBefore: before,
      selectionAfter: this.model.viewAdapter()
        ? this.parts.fragments!.capture()
        : null,
      ops: changes.reduce<Op[]>(
        (ops, change) =>
          ops.concat(
            this.owner.runSteps.textOps(
              idOf(change.run),
              change.before,
              change.after,
            ),
          ),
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
    if (!this.model.viewAdapter() && !this.composing) {
      this.compositionGesture = null;
    }
  };

  readonly onCompositionStart = (event: Event) => {
    this.release();
    this.composing = false;
    this.committing = null;
    this.composedMark = null;
    if (this.api.editing.isEnabled()) {
      const mark = this.owner.marks.pendingApplies(this.selected())
        ? this.owner.marks.pending
        : null;
      if (!this.beginComposition()) {
        this.abortComposition(event);
        return;
      }
      this.composing = true;
      this.watchSelection();
      const at = mark === null ? null : this.owner.caret.spanOf({});
      if (at !== null && at.start.run !== null) {
        this.composedMark = { mark: mark!, start: at.start };
        this.owner.marks.dropPending();
      }
    }
  };

  readonly onInput = (event: Event) => {
    if (this.waiting !== null) {
      this.waitOn();
    }
    if (this.api.editing.isEnabled()) {
      const view = this.model.viewAdapter();
      // the view may have lost the run, and the final text is to come
      if (view && this.committing) {
        return;
      }
      if (view) {
        view.compositionSync();
      }
      this.owner.history.withView(this.recordWritten);
      if (view && !(event as InputEvent).isComposing) {
        view.compositionEnd();
        this.compositionGesture = null;
      }
      if (!this.composing) {
        this.release();
      }
    }
  };

  // for a browser that writes a composition without an `input` for it
  readonly onCompositionEnd = () => {
    this.composing = false;
    if (this.waiting !== null) {
      this.patience?.();
      // WebKit writes the final text after it
      this.context.timeout(this.waiting, 0);
      this.waiting = null;
    }
    this.release();
    if (this.api.editing.isEnabled()) {
      const view = this.model.viewAdapter();
      // taken away, and nothing put in
      if (view && this.committing) {
        this.commitComposition("");
      }
      if (view) {
        view.compositionSync();
      }
      this.owner.history.withView(this.recordWritten);
      if (view) {
        view.compositionEnd();
      }
      this.compositionGesture = null;
      this.markComposed();
    }
    this.committing = null;
  };

  /// Whether @p ops would take the run being composed in elsewhere. If so
  /// @p then runs once the composition ended.
  readonly awaited = (ops: Op[], then: () => void) => {
    const run = runOf(this.caretPoint()?.startContainer);
    // a view composes in a copy, which `finishComposition` ends
    if (!this.composing || this.model.viewAdapter() || run === null) {
      return false;
    }
    const holds = (name: string, id?: ElementId) =>
      id !== undefined &&
      this.context.find(`[${name}="${String(id)}"]`)?.contains(run) === true;
    const moves = ops.some(
      (op) =>
        (!keepsRuns(op) &&
          [op.id, op.paragraph, op.next].some((id) =>
            holds("data-odr-id", id),
          )) ||
        (/^(move|remove)Slide$/.test(op.op) && holds("data-odr-page", op.page)),
    );
    if (moves) {
      this.waiting = then;
      this.waitOn();
    }
    return moves;
  };

  private waitOn() {
    this.patience?.();
    this.patience = this.context.timeout(this.endComposition, PATIENCE);
  }

  /// Ends the composition with what it wrote so far. Browsers do so as the
  /// focus goes, not as a script moves the caret.
  private readonly endComposition = () => {
    const at = this.owner.caret.spanOf({});
    this.model.root.blur();
    if (this.composing) {
      this.onCompositionEnd();
    }
    this.model.root.focus({ preventScroll: true });
    if (at !== null) {
      this.edits.restore(at.start);
    }
  };

  /// Puts the mark that waited for the composed text on it, as one undo with
  /// the text.
  private markComposed() {
    const composed = this.composedMark;
    this.composedMark = null;
    const at = composed === null ? null : this.owner.caret.spanOf({});
    if (
      at === null ||
      !isCollapsed(at) ||
      at.start.run !== composed!.start.run ||
      at.start.offset <= composed!.start.offset ||
      this.api.editing.scope() === "paragraph"
    ) {
      return;
    }
    // a save may have emptied the log since
    this.owner.history.gesture =
      this.owner.history.done.length > 0
        ? this.owner.history.done[this.owner.history.done.length - 1].gesture!
        : this.owner.history.gesture + 1;
    this.owner.history.withView(() => {
      const marked = this.owner.marks.markRange(
        { start: composed!.start, end: at.start },
        composed!.mark,
      );
      if (marked !== null) {
        this.edits.restore(marked.end);
      }
    });
  }

  /// Takes the `beforeinput` @p event at @p at of what the browser writes itself;
  /// the `input` after it is recorded.
  beforeComposed(event: InputEvent, at: Span | null) {
    const type = event.inputType;
    if (!this.beginComposition()) {
      this.abortComposition(event);
      return;
    }
    if (
      type === "insertFromComposition" &&
      this.committing &&
      event.cancelable
    ) {
      event.preventDefault();
      this.commitComposition(this.parts.editing.insertedText(event));
      return;
    }
    this.watchSelection();
    if (
      type === "deleteCompositionText" &&
      at !== null &&
      at.end.run !== null
    ) {
      // a view keeps one gesture for all of a composition
      this.compositionGesture ??= this.owner.history.gesture;
      this.committing = {
        // the start may be stated as the end of the run before
        start: at.start.run === at.end.run ? at.start : startOf(at.end.run),
        end: at.end,
        gesture: this.compositionGesture,
      };
    }
  }
}
