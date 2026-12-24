// What the browser writes itself, a composition above all.
//
// A composition cannot be cancelled, so the browser writes and the editor
// records each change after its `input`: an Android keyboard holds one open
// on the word under the caret for as long as the caret stays there.

import type { Op } from "../odr.ts";
import { isCollapsed, pointIn } from "./caret.ts";
import type { Place, RunPlace, Span } from "./caret.ts";
import type { TextChange } from "./coalesce.ts";
import {
  idOf,
  isLineBox,
  paragraphOf,
  refreshLineBox,
  runsOf,
} from "./model.ts";
import type { SelectionView, StepSelection } from "./model.ts";
import type { NodePlace } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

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

export class Composition extends Part<TextEditor> {
  // the runs the browser may write into, each with the text it held before
  private unrecorded: WatchedRun[] = [];
  private compositionGesture: number | null = null;

  // between its start and its end the caret is the browser's: WebKit gives a
  // composition up where a script moves it
  private composing = false;

  // where WebKit took composed text away to put the final text in
  private committing: Commit | null = null;

  /// Puts the caret into @p run, which holds no text. The browser keeps none in
  /// an empty run and would write beside it; it takes the `<br>` away as it
  /// writes.
  private caretInEmpty(run: HTMLElement) {
    run.textContent = "";
    run.appendChild(document.createElement("br"));
    const range = document.createRange();
    range.setStart(run, 0);
    range.collapse(true);
    this.owner.model.selectSource(range);
  }

  /// Gives the browser a run to write into where the caret's line is empty: no
  /// operation can name text beside the runs.
  private openRun() {
    const at = this.owner.caret.rangeOf({});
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
      this.owner.state.gesture += 1;
      run = this.owner.history.perform(
        this.owner.steps.appendRun(paragraph, ""),
      ).run;
      // the first text goes with it in one undo
      this.compositionGesture = this.owner.state.gesture;
    }
    this.caretInEmpty(run);
  }

  /// Takes what the selection covers past its first run, so the browser writes
  /// over text of one run: over more it takes runs away, joins paragraphs and
  /// writes beside the runs. Where that is refused the text goes to one end, as
  /// a composition cannot be cancelled.
  private narrowToRun() {
    const at = this.owner.caret.rangeOf({});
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
    this.owner.state.gesture += 1;
    const outside = this.owner.model.outOfScope(at);
    const caret = outside ? null : this.owner.edits.replaceRange(at, kept);
    if (caret === null) {
      this.owner.model.refuse(null, outside ? "outOfScope" : "range", at);
      this.owner.edits.restore(at.start.run === null ? at.end : at.start);
      return;
    }
    // the first text goes with it in one undo
    this.compositionGesture = this.owner.state.gesture;
    this.owner.edits.restore(caret);
    if (kept !== "") {
      const range = document.createRange();
      range.setStart(...pointIn(at.start as RunPlace));
      range.setEnd(...pointIn(caret as RunPlace));
      this.owner.model.selectSource(range);
    }
  }

  private beginComposition() {
    const view = this.owner.model.viewAdapter();
    if (!view) {
      if (this.composing) return true;
      this.owner.model.withView(() => {
        this.narrowToRun();
        this.openRun();
      });
      return true;
    }
    if (view.isComposing()) return true;
    const at = this.owner.caret.rangeOf({});
    if (!at || this.owner.model.outOfScope(at)) {
      this.owner.model.refuse(null, at ? "outOfScope" : "range", at);
      return false;
    }
    let caret = null as Place | null;
    if (!isCollapsed(at) || at.start.run === null) {
      const run =
        at.lineBreak === undefined && at.boundary !== true
          ? at.start.run
          : null;
      const from = at.start.offset;
      const until = run === at.end.run ? at.end.offset : undefined;
      const kept = run === null ? "" : run.textContent.slice(from, until);
      this.owner.model.withView(() => {
        this.owner.state.gesture += 1;
        this.compositionGesture = this.owner.state.gesture;
        // the browser writes over what is left selected, in its run
        caret = this.owner.edits.replaceRange(at, kept);
        if (caret && caret.run === null) {
          const inserted = this.owner.history.perform(
            this.owner.steps.appendRun(caret.paragraph, ""),
          );
          caret = { ...caret, run: inserted.run } as RunPlace;
        }
        if (caret) this.owner.edits.restore(caret);
      });
      if (!caret) {
        this.compositionGesture = null;
        this.owner.model.refuse(null, "range", at);
        return false;
      }
      const to = from + kept.length;
      if (kept !== "" && !view.selectInFragment(run!, from, to)) {
        // it lies on two pages
        this.owner.model.withView(() => {
          const end: Place = {
            run: run!,
            offset: to,
            paragraph: at.start.paragraph,
          };
          caret = this.owner.edits.replaceRange({ start: at.start, end }, "");
          this.owner.edits.restore(caret!);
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

  private abortComposition(event: Event) {
    if (event.cancelable) event.preventDefault();
    event.stopImmediatePropagation();
    this.owner.model.root.blur();
  }

  readonly finishComposition = () => {
    const view = this.owner.model.viewAdapter();
    if (!view || !view.isComposing()) return;
    this.owner.model.root.blur();
    // Some keyboards omit compositionend when the editable host loses focus.
    if (view.isComposing()) {
      view.compositionSync();
      this.recordWritten();
      view.compositionEnd();
      this.compositionGesture = null;
    }
  };

  private readonly watch = (run: HTMLElement) => {
    for (let i = 0; i < this.unrecorded.length; ++i) {
      if (this.unrecorded[i].run === run) {
        return;
      }
    }
    // WebKit takes a paragraph away with its last text
    const places: NodePlace[] = [];
    for (
      let node: Node = run;
      node !== this.owner.model.root;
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
        : (
            (this.owner.model.viewAdapter() ||
              this.owner.model.plainView) as SelectionView
          ).capture(),
    });
  };

  /// All runs of the paragraph: beside an empty run the browser writes into the
  /// next one that holds text.
  private watchSelection() {
    const at = this.owner.caret.rangeOf({});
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
  private commitComposition(text: string) {
    const at = this.committing!;
    const view = this.owner.model.viewAdapter();
    this.committing = null;
    this.owner.state.gesture = at.gesture;
    this.owner.model.withView(() => {
      this.owner.edits.restore(
        this.owner.edits.replaceRange(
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
    for (let i = 0; i < this.unrecorded.length; ++i) {
      const entry = this.unrecorded[i];
      const after = entry.run.textContent;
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
    if (this.compositionGesture === null) this.owner.state.gesture += 1;
    else this.owner.state.gesture = this.compositionGesture;
    this.owner.history.record({
      selectionBefore: before,
      selectionAfter: this.owner.model.viewAdapter()
        ? this.parts.documentView!.capture()
        : null,
      ops: changes.reduce<Op[]>(
        (ops, change) =>
          ops.concat(
            this.owner.steps.textOps(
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
    if (!this.owner.model.viewAdapter()) this.compositionGesture = null;
  };

  readonly onCompositionStart = (event: Event) => {
    this.composing = false;
    this.committing = null;
    this.owner.state.composedMark = null;
    if (this.api.editing.isEnabled()) {
      const mark = this.owner.marks.pendingApplies(this.owner.caret.rangeOf({}))
        ? this.owner.state.pending
        : null;
      if (!this.beginComposition()) {
        this.abortComposition(event);
        return;
      }
      this.composing = true;
      this.watchSelection();
      const at = mark === null ? null : this.owner.caret.rangeOf({});
      if (at !== null && at.start.run !== null) {
        this.owner.state.composedMark = { mark: mark!, start: at.start };
        this.owner.marks.dropPending();
      }
    }
  };

  readonly onInput = (event: Event) => {
    if (this.api.editing.isEnabled()) {
      const view = this.owner.model.viewAdapter();
      // the view may have lost the run, and the final text is to come
      if (view && this.committing) return;
      if (view) view.compositionSync();
      this.owner.model.withView(this.recordWritten);
      if (view && !(event as InputEvent).isComposing) {
        view.compositionEnd();
        this.compositionGesture = null;
      }
    }
  };

  // for a browser that writes a composition without an `input` for it
  readonly onCompositionEnd = () => {
    this.composing = false;
    if (this.api.editing.isEnabled()) {
      const view = this.owner.model.viewAdapter();
      // taken away, and nothing put in
      if (view && this.committing) this.commitComposition("");
      if (view) view.compositionSync();
      this.owner.model.withView(this.recordWritten);
      if (view) view.compositionEnd();
      this.compositionGesture = null;
      this.markComposed();
    }
    this.committing = null;
  };

  /// Puts the mark that waited for the composed text on it, as one undo with
  /// the text.
  private markComposed() {
    const composed = this.owner.state.composedMark;
    this.owner.state.composedMark = null;
    const at = composed === null ? null : this.owner.caret.rangeOf({});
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
    this.owner.state.gesture =
      this.owner.history.done.length > 0
        ? this.owner.history.done[this.owner.history.done.length - 1].gesture!
        : this.owner.state.gesture + 1;
    this.owner.model.withView(() => {
      const marked = this.owner.marks.markRange(
        { start: composed!.start, end: at.start },
        composed!.mark,
      );
      if (marked !== null) {
        this.owner.edits.restore(marked.end);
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
      if (this.compositionGesture === null)
        this.compositionGesture = this.owner.state.gesture;
      this.committing = {
        // the start may be stated as the end of the run before
        start:
          at.start.run === at.end.run
            ? at.start
            : { run: at.end.run, offset: 0, paragraph: at.end.paragraph },
        end: at.end,
        gesture: this.compositionGesture,
      };
    }
  }
}
