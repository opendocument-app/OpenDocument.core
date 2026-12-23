// What the reader types, pastes and composes, turned into steps.
(function () {
  "use strict";

  var odr = window.odr;
  var shared = odr.documentEditor;
  if (shared === undefined) {
    return;
  }

  // of `model.js`
  var listen = shared.listen;
  var root = shared.root;
  var viewAdapter = shared.viewAdapter;
  var withView = shared.withView;
  var plainView = shared.plainView;
  var selectSource = shared.selectSource;
  var idOf = shared.idOf;
  var FIELD = shared.FIELD;
  var MARKER = shared.MARKER;
  var paragraphOf = shared.paragraphOf;
  var runsOf = shared.runsOf;
  var isLineBox = shared.isLineBox;
  var breaksOf = shared.breaksOf;
  var trailingBreakOf = shared.trailingBreakOf;
  var refreshLineBox = shared.refreshLineBox;
  var isListBox = shared.isListBox;
  var paragraphAfter = shared.paragraphAfter;
  var paragraphBefore = shared.paragraphBefore;
  var offers = shared.offers;
  var outOfScope = shared.outOfScope;
  var refuse = shared.refuse;

  // of `caret.js`
  var isCollapsed = shared.isCollapsed;
  var samePlace = shared.samePlace;
  var pointIn = shared.pointIn;
  var placeCaret = shared.placeCaret;
  var showsNothing = shared.showsNothing;
  var boundaryBetween = shared.boundaryBetween;
  var gapOf = shared.gapOf;
  var besideOf = shared.besideOf;
  var contentsOf = shared.contentsOf;
  var holdsField = shared.holdsField;
  var holdsContent = shared.holdsContent;
  var rangeBetween = shared.rangeBetween;
  var rangeOf = shared.rangeOf;
  var removableWhole = shared.removableWhole;
  var coversOnlyText = shared.coversOnlyText;
  var paragraphsBetween = shared.paragraphsBetween;
  var runAfter = shared.runAfter;
  var takingBreak = shared.takingBreak;
  var boundary = shared.boundary;
  var selectedWhole = shared.selectedWhole;

  // of `lists.js`
  var listOf = shared.listOf;
  var isBare = shared.isBare;
  var setParagraphList = shared.setParagraphList;

  // of `steps.js`
  var textOps = shared.textOps;
  var setRunText = shared.setRunText;
  var insertRun = shared.insertRun;
  var appendRun = shared.appendRun;
  var insertLineBreak = shared.insertLineBreak;
  var styledLineOf = shared.styledLineOf;
  var removeElement = shared.removeElement;
  var splitParagraph = shared.splitParagraph;
  var mergeParagraph = shared.mergeParagraph;
  var insertParagraph = shared.insertParagraph;

  // of `session.js`
  var done = shared.done;
  var perform = shared.perform;
  var record = shared.record;

  // of `format.js`
  var toggling = shared.toggling;
  var aligning = shared.aligning;
  var markRange = shared.markRange;
  var dropPending = shared.dropPending;
  var pendingApplies = shared.pendingApplies;
  var listTargets = shared.listTargets;
  var shiftLevels = shared.shiftLevels;
  var format = shared.format;
  var toggle = shared.toggle;
  var applyPending = shared.applyPending;

  // ------------------------------------------------------------------ edits

  /// Replaces what @p at covers with @p text, and answers where the caret
  /// then sits. One run, several runs, or several paragraphs - the last case
  /// merges what is left of the two ends into one paragraph.
  function replaceRange(at, text) {
    var start = at.start;
    var end = at.end;

    if (at.lineBreak !== undefined) {
      perform(removeElement(at.lineBreak));
      return text === ""
        ? start
        : replaceRange({ start: start, end: start }, text);
    }

    // the boundary alone goes, so what either paragraph holds moves with it
    if (at.boundary === true) {
      perform(mergeParagraph(start.paragraph));
      // an empty paragraph took the runs of the next, so the caret opens them
      var opened = runsOf(start.paragraph)[0];
      var joined =
        start.run === null && opened !== undefined
          ? { run: opened, offset: 0, paragraph: start.paragraph }
          : start;
      return text === ""
        ? joined
        : replaceRange({ start: joined, end: joined }, text);
    }

    // Everything the range covers has to be expressible before any of it is
    // applied, or a refusal would leave half an edit on the page.
    var between =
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
      var opened = perform(appendRun(start.paragraph, text));
      return {
        run: opened.run,
        offset: text.length,
        paragraph: start.paragraph,
      };
    }

    var head = start.run.textContent.slice(0, start.offset);
    var caret = {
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

    var tail = end.run.textContent.slice(end.offset);
    perform(setRunText(start.run, head + text));

    removeRunsBetween(start.paragraph, start.run, end.run);
    perform(setRunText(end.run, tail));
    return caret;
  }

  /// Whether @p place can end a range that reaches to @p other.
  function isEndOf(place, other) {
    return (
      place.run !== null ||
      (place.paragraph !== other.paragraph && showsNothing(place.paragraph))
    );
  }

  /// `replaceRange` over several paragraphs: what is left of each end joins,
  /// and what lies @p between goes whole.
  function joinOver(start, end, between, text) {
    if (start.run !== null) {
      var head = start.run.textContent.slice(0, start.offset);
      perform(setRunText(start.run, head + text));
      removeRunsBetween(start.paragraph, start.run, null);
    }
    if (end.run !== null) {
      var tail = end.run.textContent.slice(end.offset);
      removeRunsBetween(end.paragraph, null, end.run);
      perform(setRunText(end.run, tail));
    }

    // one in a list empties and merges, which takes its item along
    for (var i = 0; i < between.length; ++i) {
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
    var caret = { run: end.run, offset: 0, paragraph: start.paragraph };
    return text === ""
      ? caret
      : replaceRange({ start: caret, end: caret }, text);
  }

  /// Whether @p start is the end of a paragraph and @p end the start of the
  /// next, with nothing between them but fields, markers and line boxes.
  function onlyBoundary(start, end) {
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
    var probe = document.createRange();
    probe.setStartAfter(start.run);
    probe.setEndBefore(end.run);
    var fragment = contentsOf(probe, FIELD + "," + MARKER);
    if (/\S/.test(fragment.textContent)) {
      return false;
    }
    var addressed = fragment.querySelectorAll("[data-odr-id]");
    for (var i = 0; i < addressed.length; ++i) {
      if (addressed[i].tagName !== "X-P") {
        return false;
      }
    }
    return true;
  }

  /// What @p paragraph holds that an operation can name, in document order:
  /// its runs, and anything a range takes away whole.
  function addressedIn(paragraph) {
    return Array.prototype.filter.call(
      paragraph.querySelectorAll("[data-odr-id]"),
      function (element) {
        return (
          (element.tagName === "X-S" || removableWhole(element)) &&
          paragraphOf(element) === paragraph
        );
      },
    );
  }

  /// Removes what @p paragraph holds strictly between @p after and @p before;
  /// a null end means from the first, or to the last.
  function removeRunsBetween(paragraph, after, before) {
    var held = addressedIn(paragraph);
    var from = after === null ? 0 : held.indexOf(after) + 1;
    var to = before === null ? held.length : held.indexOf(before);
    for (var i = from; i < to; ++i) {
      perform(removeElement(held[i]));
    }
  }

  /// Whether a field sits right before @p place. A paragraph splits after a
  /// run, so a split there would move the field.
  function followsField(place) {
    return (
      place.run !== null &&
      place.offset === 0 &&
      holdsField(besideOf(place.run, -1))
    );
  }

  /// Whether a field sits right after @p place.
  function precedesField(place) {
    return (
      place.run !== null &&
      place.offset === place.run.textContent.length &&
      holdsField(besideOf(place.run, 1))
    );
  }

  /// Enter: what the caret covers goes, and the paragraph splits where it
  /// then sits. Answers where the caret lands, which is the head of the new
  /// paragraph.
  function splitAt(at) {
    // refused before anything changes
    if (followsField(at.start)) {
      return null;
    }
    var caret = replaceRange(at, "");
    if (caret === null) {
      return null;
    }
    var paragraph = caret.paragraph;

    if (caret.run === null) {
      var empty = perform(insertParagraph(paragraph));
      return { paragraph: empty.paragraph, run: null, offset: 0 };
    }

    var after = caret.run;
    if (caret.offset >= caret.run.textContent.length) {
      // the caret is at the end of its run: nothing has to be cut
    } else if (caret.offset === 0) {
      var runs = runsOf(paragraph);
      var before = runs.indexOf(caret.run) - 1;
      after = before < 0 ? null : runs[before];
    } else {
      var whole = caret.run.textContent;
      perform(setRunText(caret.run, whole.slice(0, caret.offset)));
      perform(insertRun(caret.run, "after", whole.slice(caret.offset)));
    }

    var split = perform(splitParagraph(paragraph, after));
    var tailRuns = runsOf(split.tail);
    return {
      paragraph: split.tail,
      run: tailRuns.length === 0 ? null : tailRuns[0],
      offset: 0,
    };
  }

  /// What the caret covers goes, and what `make(anchor, where)` makes goes
  /// where it then sits, cutting the run there. Answers where the caret
  /// lands: past it, which `after` names where no run follows.
  function insertAt(at, make) {
    var caret = replaceRange(at, "");
    if (caret === null) {
      return null;
    }
    var run = caret.run;
    var paragraph = caret.paragraph;
    var past = function (element) {
      return { run: null, offset: 0, paragraph: paragraph, after: element };
    };
    if (run === null) {
      return past(perform(make(paragraph, "parent")).element);
    }
    if (caret.offset === 0) {
      perform(make(run, "before"));
      return caret;
    }
    var text = run.textContent;
    if (caret.offset < text.length) {
      perform(setRunText(run, text.slice(0, caret.offset)));
      var tail = perform(insertRun(run, "after", text.slice(caret.offset)));
      perform(make(run, "after"));
      return { run: tail.run, offset: 0, paragraph: paragraph };
    }
    var made = perform(make(run, "after"));
    var next = runAfter(run);
    return next !== null && next.paragraph === paragraph
      ? { run: next.run, offset: 0, paragraph: paragraph }
      : past(made.element);
  }

  /// Shift+Enter: a line break at the caret.
  function breakLineAt(at) {
    return insertAt(at, insertLineBreak);
  }

  /// Puts the caret where an edit left it: in a run, past a line break, or in
  /// a paragraph holding no run, which has nowhere but itself.
  function restore(caret) {
    if (caret.run !== null) {
      placeCaret(caret.run, caret.offset);
      return;
    }
    var range = document.createRange();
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
  var replacing = {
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
  var extending = { deleteContentBackward: -1, deleteContentForward: 1 };

  /// The run before @p run, reaching into the paragraph before where it is
  /// the first - which is what Backspace at a paragraph start does.
  function runBefore(run) {
    var paragraph = paragraphOf(run);
    var runs = runsOf(paragraph);
    var at = runs.indexOf(run);
    if (at > 0) {
      return { run: runs[at - 1], paragraph: paragraph };
    }
    var previous = paragraphBefore(paragraph);
    if (previous === null) {
      return null;
    }
    var before = runsOf(previous);
    return before.length === 0
      ? null
      : { run: before[before.length - 1], paragraph: previous };
  }

  /// The line break or picture between @p run and the run beside it on the
  /// @p direction side, nearest to @p run; null where there is none.
  function objectBeside(run, direction) {
    var gap = besideOf(run, direction);
    var paragraph = paragraphOf(run);
    var breaks = breaksOf(paragraph);
    // one at the paragraph's edge moves along as the boundary goes
    var beside = direction < 0 ? runBefore(run) : runAfter(run);
    var inside = beside !== null && beside.paragraph === paragraph;
    var objects = addressedIn(paragraph).filter(function (element) {
      return (
        gap.intersectsNode(element) &&
        (breaks.indexOf(element) !== -1 ||
          (inside &&
            removableWhole(element) &&
            element.querySelector("img") !== null))
      );
    });
    // the frame around a picture comes ahead of what it holds
    var nearest = objects[direction < 0 ? objects.length - 1 : 0];
    return nearest === undefined
      ? null
      : objects.find(function (object) {
          return object.contains(nearest);
        });
  }

  /// Grows a collapsed range by the one character a delete key takes, or by
  /// the line break or paragraph boundary it stands at - which takes no
  /// character. Null where there is nothing to take.
  function extendForDelete(at, direction) {
    if (at.lineBreak !== undefined || !isCollapsed(at)) {
      return at;
    }
    var place = at.start;
    if (place.run === null) {
      // past a line break no run follows
      var trailing = direction < 0 ? trailingBreakOf(place.paragraph) : null;
      if (trailing === null) {
        // Backspace past content no run carries, a picture, is not the key's
        if (direction < 0 && !showsNothing(place.paragraph)) {
          return null;
        }
        var other =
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
      var last = runsOf(place.paragraph).pop();
      var end =
        last === undefined
          ? place
          : {
              run: last,
              offset: last.textContent.length,
              paragraph: place.paragraph,
            };
      return takingBreak(end, trailing);
    }
    var step = function (run, offset, by) {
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
      var lineBefore = objectBeside(place.run, -1);
      if (lineBefore !== null) {
        return takingBreak(place, lineBefore);
      }
      // a field takes no character, and the one beyond it is not the key's
      if (holdsField(besideOf(place.run, -1))) {
        return null;
      }
      var before = runBefore(place.run);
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
    var lineAfter = objectBeside(place.run, 1);
    if (lineAfter !== null) {
      return takingBreak(place, lineAfter);
    }
    if (holdsField(besideOf(place.run, 1))) {
      return null;
    }
    var after = runAfter(place.run);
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
  var unrecorded = [];
  var compositionGesture = null;
  // between its start and its end the caret is the browser's: WebKit gives a
  // composition up where a script moves it
  var composing = false;
  // the pending mark for composed text, and where that starts
  shared.composedMark = null;
  // where WebKit took composed text away to put the final text in
  var committing = null;

  /// Puts the caret into @p run, which holds no text. The browser keeps none in
  /// an empty run and would write beside it; it takes the `<br>` away as it
  /// writes.
  function caretInEmpty(run) {
    run.textContent = "";
    run.appendChild(document.createElement("br"));
    var range = document.createRange();
    range.setStart(run, 0);
    range.collapse(true);
    selectSource(range);
  }

  /// Gives the browser a run to write into where the caret's line is empty: no
  /// operation can name text beside the runs.
  function openRun() {
    var at = rangeOf({});
    if (!at || !isCollapsed(at)) {
      return;
    }
    var paragraph = at.start.paragraph;
    var run = at.start.run;
    if (
      paragraph.textContent !== "" ||
      paragraph.querySelector("img,br[data-odr-id]")
    ) {
      return;
    }
    if (run === null) {
      shared.gesture += 1;
      run = perform(appendRun(paragraph, "")).run;
      // the first text goes with it in one undo
      compositionGesture = shared.gesture;
    }
    caretInEmpty(run);
  }

  /// Takes what the selection covers past its first run, so the browser writes
  /// over text of one run: over more it takes runs away, joins paragraphs and
  /// writes beside the runs. Where that is refused the text goes to one end, as
  /// a composition cannot be cancelled.
  function narrowToRun() {
    var at = rangeOf({});
    if (
      !at ||
      (at.lineBreak === undefined &&
        at.boundary !== true &&
        at.start.run === at.end.run &&
        at.start.paragraph === at.end.paragraph)
    ) {
      return;
    }
    var run = at.lineBreak === undefined ? at.start.run : null;
    var kept = run === null ? "" : run.textContent.slice(at.start.offset);
    shared.gesture += 1;
    var outside = outOfScope(at);
    var caret = outside ? null : replaceRange(at, kept);
    if (caret === null) {
      refuse(null, outside ? "outOfScope" : "range", at);
      restore(at.start.run === null ? at.end : at.start);
      return;
    }
    // the first text goes with it in one undo
    compositionGesture = shared.gesture;
    restore(caret);
    if (kept !== "") {
      var range = document.createRange();
      range.setStart.apply(range, pointIn(at.start));
      range.setEnd.apply(range, pointIn(caret));
      selectSource(range);
    }
  }

  function beginComposition() {
    var view = viewAdapter();
    if (!view) {
      if (composing) return true;
      withView(function () {
        narrowToRun();
        openRun();
      });
      return true;
    }
    if (view.isComposing()) return true;
    var at = rangeOf({});
    if (!at || outOfScope(at)) {
      refuse(null, at ? "outOfScope" : "range", at);
      return false;
    }
    if (!isCollapsed(at) || at.start.run === null) {
      var caret;
      var run =
        at.lineBreak === undefined && at.boundary !== true
          ? at.start.run
          : null;
      var from = at.start.offset;
      var until = run === at.end.run ? at.end.offset : undefined;
      var kept = run === null ? "" : run.textContent.slice(from, until);
      withView(function () {
        shared.gesture += 1;
        compositionGesture = shared.gesture;
        // the browser writes over what is left selected, in its run
        caret = replaceRange(at, kept);
        if (caret && caret.run === null) {
          var inserted = perform(appendRun(caret.paragraph, ""));
          caret.run = inserted.run;
        }
        if (caret) restore(caret);
      });
      if (!caret) {
        compositionGesture = null;
        refuse(null, "range", at);
        return false;
      }
      var to = from + kept.length;
      if (kept !== "" && !view.selectInFragment(run, from, to)) {
        // it lies on two pages
        withView(function () {
          var end = { run: run, offset: to, paragraph: at.start.paragraph };
          caret = replaceRange({ start: at.start, end: end }, "");
          restore(caret);
        });
      }
    }
    if (view.compositionStart()) return true;
    // A native caret may sit beside a run, at the paragraph's edge.
    var place = caret || at.start;
    if (place.run === null) return false;
    var selection = view.capture();
    var point = {
      element: place.run,
      offset: place.offset,
      affinity: selection && selection.focus.affinity,
    };
    view.restore({ anchor: point, focus: point });
    return view.compositionStart();
  }

  function abortComposition(event) {
    if (event.cancelable) event.preventDefault();
    event.stopImmediatePropagation();
    root.blur();
  }

  function finishComposition() {
    var view = viewAdapter();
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

  if (odr.documentView) odr.documentView.finishComposition = finishComposition;

  function watch(run) {
    for (var i = 0; i < unrecorded.length; ++i) {
      if (unrecorded[i].run === run) {
        return;
      }
    }
    // WebKit takes a paragraph away with its last text
    var places = [];
    for (var node = run; node !== root; node = node.parentNode) {
      places.unshift({
        node: node,
        parent: node.parentNode,
        next: node.nextSibling,
      });
    }
    unrecorded.push({
      run: run,
      paragraph: paragraphOf(run),
      places: places,
      before: run.textContent,
      // the first one's is what undo goes back to
      selection: unrecorded.length
        ? null
        : (viewAdapter() || plainView).capture(),
    });
  }

  /// All runs of the paragraph: beside an empty run the browser writes into the
  /// next one that holds text.
  function watchSelection() {
    var at = rangeOf({});
    if (at) {
      runsOf(at.start.paragraph).forEach(watch);
      runsOf(at.end.paragraph).forEach(watch);
    }
  }

  /// The browser takes a run away with the last of its text. The file keeps it,
  /// and so does the page, for what is typed next.
  function putRunBack(entry) {
    // a paragraph goes too only where WebKit takes composed text away
    if (committing === null && !entry.paragraph.isConnected) {
      return;
    }
    // it may have gone with its text still in it, and a `<br>` in its place
    entry.run.textContent = "";
    entry.places.forEach(function (place) {
      if (place.node.parentNode !== place.parent) {
        var next = place.next;
        place.parent.insertBefore(
          place.node,
          next !== null && next.parentNode === place.parent ? next : null,
        );
      }
    });
    var paragraph = entry.paragraph;
    Array.prototype.filter
      .call(paragraph.childNodes, isLineBox)
      .forEach(function (box) {
        box.remove();
      });
    refreshLineBox(paragraph);
  }

  /// Puts the final text where the composed was, which WebKit may have taken
  /// away with its run; under a view the source still holds it. One undo takes
  /// both.
  function commitComposition(text) {
    var at = committing;
    var view = viewAdapter();
    committing = null;
    shared.gesture = at.gesture;
    withView(function () {
      restore(
        replaceRange({ start: at.start, end: view ? at.end : at.start }, text),
      );
    });
    if (view) {
      view.compositionEnd(true);
      compositionGesture = null;
    }
  }

  /// One step for what the browser wrote into the watched runs.
  function recordWritten() {
    var before = unrecorded.length ? unrecorded[0].selection : null;
    var changes = [];
    var first = null;
    // the last first, as each goes ahead of what followed it
    unrecorded
      .slice()
      .reverse()
      .forEach(function (entry) {
        if (!entry.run.isConnected) {
          putRunBack(entry);
          first = entry.run;
        }
      });
    if (
      first !== null &&
      first.isConnected &&
      paragraphOf(first).textContent === ""
    ) {
      caretInEmpty(first);
    }
    for (var i = 0; i < unrecorded.length; ++i) {
      var entry = unrecorded[i];
      var after = entry.run.textContent;
      if (after === entry.before) {
        continue;
      }
      if (!entry.run.isConnected) {
        odr.onError(
          odr.errorCodes.unnameableEdit,
          "an edit landed where no operation can name it",
        );
        continue;
      }
      changes.push({ run: entry.run, before: entry.before, after: after });
    }
    unrecorded = [];
    if (changes.length === 0) {
      return;
    }
    if (compositionGesture === null) shared.gesture += 1;
    else shared.gesture = compositionGesture;
    record({
      selectionBefore: before,
      selectionAfter: viewAdapter() ? odr.documentView.capture() : null,
      ops: changes.reduce(function (ops, change) {
        return ops.concat(
          textOps(idOf(change.run), change.before, change.after),
        );
      }, []),
      apply: function () {
        changes.forEach(function (change) {
          change.run.textContent = change.after;
        });
      },
      revert: function () {
        changes.forEach(function (change) {
          change.run.textContent = change.before;
        });
      },
    });
    if (!viewAdapter()) compositionGesture = null;
  }

  listen(root, "compositionstart", function (event) {
    composing = false;
    committing = null;
    shared.composedMark = null;
    if (odr.editing.isEnabled()) {
      var mark = pendingApplies(rangeOf({})) ? shared.pending : null;
      if (!beginComposition()) {
        abortComposition(event);
        return;
      }
      composing = true;
      watchSelection();
      var at = mark === null ? null : rangeOf({});
      if (at !== null && at.start.run !== null) {
        shared.composedMark = { mark: mark, start: at.start };
        dropPending();
      }
    }
  });

  listen(root, "input", function (event) {
    if (odr.editing.isEnabled()) {
      var view = viewAdapter();
      // the view may have lost the run, and the final text is to come
      if (view && committing) return;
      if (view) view.compositionSync();
      withView(recordWritten);
      if (view && !event.isComposing) {
        view.compositionEnd();
        compositionGesture = null;
      }
    }
  });

  // for a browser that writes a composition without an `input` for it
  listen(root, "compositionend", function () {
    composing = false;
    if (odr.editing.isEnabled()) {
      var view = viewAdapter();
      // taken away, and nothing put in
      if (view && committing) commitComposition("");
      if (view) view.compositionSync();
      withView(recordWritten);
      if (view) view.compositionEnd();
      compositionGesture = null;
      markComposed();
    }
    committing = null;
  });

  /// Puts the mark that waited for the composed text on it, as one undo with
  /// the text.
  function markComposed() {
    var composed = shared.composedMark;
    shared.composedMark = null;
    var at = composed === null ? null : rangeOf({});
    if (
      at === null ||
      !isCollapsed(at) ||
      at.start.run !== composed.start.run ||
      at.start.offset <= composed.start.offset ||
      odr.editing.scope() === "paragraph"
    ) {
      return;
    }
    // a save may have emptied the log since
    shared.gesture =
      done.length > 0 ? done[done.length - 1].gesture : shared.gesture + 1;
    withView(function () {
      var marked = markRange(
        { start: composed.start, end: at.start },
        composed.mark,
      );
      if (marked !== null) {
        restore(marked.end);
      }
    });
  }

  listen(root, "beforeinput", function (event) {
    if (!event.cancelable || /Composition/.test(event.inputType)) {
      beforeInput(event);
      return;
    }
    withView(function () {
      beforeInput(event);
    });
    if (event.defaultPrevented) {
      revealCaret();
    }
  });

  /// Scrolls as far as the caret needs: the browser does so only for text it
  /// writes itself. A selection may end far from what the reader looks at.
  function revealCaret() {
    var selection = window.getSelection();
    if (!selection.isCollapsed || selection.rangeCount === 0) {
      return;
    }
    var caret = document.createRange();
    caret.setStart(selection.focusNode, selection.focusOffset);
    var node = caret.startContainer;
    // an empty line has no rect of its own
    var measured =
      caret.getClientRects().length > 0
        ? caret
        : node.nodeType === 1
          ? node
          : node.parentElement;
    var rect = odr.getViewportRect
      ? odr.getViewportRect(measured)
      : measured.getBoundingClientRect();
    // an on-screen keyboard shrinks only the visual viewport
    var shown = window.visualViewport;
    var top = shown ? shown.offsetTop : 0;
    var left = shown ? shown.offsetLeft : 0;
    var bottom = top + (shown ? shown.height : window.innerHeight);
    var right = left + (shown ? shown.width : window.innerWidth);
    var x = past(rect.left, rect.right, left, right);
    var y = past(rect.top, rect.bottom, top, bottom);
    if (x !== 0 || y !== 0) {
      window.scrollBy({ left: x, top: y, behavior: "instant" });
    }
  }

  /// How far @p from to @p to lies outside @p start to @p end, signed.
  function past(from, to, start, end) {
    return from < start ? from - start : Math.max(0, to - end);
  }

  function beforeInput(event) {
    // what the browser wrote before this is a gesture of its own
    recordWritten();
    shared.gesture += 1;
    var type = event.inputType;
    var at = rangeOf(event);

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
        if (compositionGesture === null) compositionGesture = shared.gesture;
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
    var alone =
      at === null ||
      (at.lineBreak === undefined &&
        at.boundary !== true &&
        at.start.run === null &&
        samePlace(at.start, at.end));
    var whole = alone ? selectedWhole() : null;
    if (at === null || whole !== null) {
      if (whole !== null) {
        event.preventDefault();
        if (/^delete/.test(type)) {
          shared.removeWhole(whole);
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
        var paragraph = at.start.paragraph;
        // a nested one goes a level higher first
        if (listOf(paragraph).level > 0) {
          shiftLevels([paragraph], -1, at);
          return;
        }
        perform(setParagraphList(paragraph, null));
        restore({ paragraph: paragraph, run: null, offset: 0 });
        return;
      }
      var split = splitAt(at);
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
      var broken = breakLineAt(at);
      if (broken === null) {
        refuse(event, "range", at);
        return;
      }
      event.preventDefault();
      restore(broken);
      return;
    }

    if (type === "insertFromPaste") {
      var pasted = event.dataTransfer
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

    var property = toggling[type];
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

    var alignment = aligning[type];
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

    var text = replacing[type];
    if (text === undefined) {
      refuse(event, "unsupportedEdit", at);
      return;
    }

    // Backspace at the start of an item takes its marker away first
    var opening = at.start.paragraph;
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

    var covering =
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

    var caret = typeOver(covering, text(event), at);
    if (caret === null) {
      refuse(event, "range", at);
      return;
    }
    event.preventDefault();
    restore((type === "insertText" && listShortcut(caret)) || caret);
  }

  /// Writes @p typed over @p covering, in the style marked at @p at for the
  /// next character; the caret after it, null where the range refuses it.
  function typeOver(covering, typed, at) {
    var caret = replaceRange(covering, typed);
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
  var listMarkers = {
    "-": "unordered",
    "*": "unordered",
    "1.": "ordered",
    "1)": "ordered",
  };

  /// Makes the paragraph a list item where @p caret follows a marker and the
  /// space just typed after it, as markdown and Word do, and answers the
  /// caret then; null where it does not. Undo brings the marker back.
  function listShortcut(caret) {
    var paragraph = caret.paragraph;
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
    var typed = caret.run.textContent.slice(0, caret.offset);
    var type = listMarkers[typed.slice(0, -1)];
    var at = { start: caret, end: caret };
    var first = done.length;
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
    var marker = { run: caret.run, offset: 0, paragraph: paragraph };
    return replaceRange({ start: marker, end: caret }, "");
  }

  /// A paste is its lines: the first replaces the selection, each one after
  /// it opens a paragraph.
  function paste(at, pasted) {
    var lines = pasted.split(/\r\n|\r|\n/);
    // refused before anything changes
    if (
      lines.length > 1 &&
      ((lines[0] === "" && followsField(at.start)) ||
        // the first split puts the field at the head of the next line
        (lines.slice(1, -1).indexOf("") !== -1 && precedesField(at.end)))
    ) {
      return false;
    }
    var caret = replaceRange(at, lines[0]);
    if (caret === null) {
      return false;
    }
    for (var i = 1; i < lines.length; ++i) {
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

  Object.assign(shared, {
    splitAt: splitAt,
    insertAt: insertAt,
    restore: restore,
    finishComposition: finishComposition,
    recordWritten: recordWritten,
    typeOver: typeOver,
  });
})();
