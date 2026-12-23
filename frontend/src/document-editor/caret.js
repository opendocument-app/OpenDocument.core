// Where the caret and the selection are: a place is a run and an offset into
// its text, or a paragraph that holds none.
(function () {
  "use strict";

  var odr = window.odr;
  var shared = odr.documentEditor;
  if (shared === undefined) {
    return;
  }

  // of `model.js`
  var root = shared.root;
  var viewAdapter = shared.viewAdapter;
  var selectSource = shared.selectSource;
  var runOf = shared.runOf;
  var FIELD = shared.FIELD;
  var MARKER = shared.MARKER;
  var LINE = shared.LINE;
  var fieldOf = shared.fieldOf;
  var paragraphOf = shared.paragraphOf;
  var runsOf = shared.runsOf;
  var breaksOf = shared.breaksOf;
  var isListBox = shared.isListBox;
  var paragraphAfter = shared.paragraphAfter;

  function isCollapsed(at) {
    return samePlace(at.start, at.end);
  }

  function samePlace(a, b) {
    return (
      a !== null &&
      b !== null &&
      a.run === b.run &&
      a.offset === b.offset &&
      a.paragraph === b.paragraph
    );
  }

  /// The text node of @p run a range can point into, made where it has none.
  function textNodeOf(run) {
    var node = run.firstChild;
    if (node === null || node.nodeType !== 3) {
      node = run.insertBefore(document.createTextNode(""), run.firstChild);
    }
    return node;
  }

  /// The DOM point of @p place, which is in a run.
  function pointIn(place) {
    var node = textNodeOf(place.run);
    return [node, Math.max(0, Math.min(place.offset, node.data.length))];
  }

  function placeCaret(run, offset) {
    var range = document.createRange();
    range.setStart.apply(range, pointIn({ run: run, offset: offset }));
    range.collapse(true);
    selectSource(range);
  }

  /// Selects from the start of @p marked's first run to the end of its last.
  function selectRange(marked) {
    var range = document.createRange();
    if (marked.start.run === null) {
      range.setStart(marked.start.paragraph, 0);
    } else {
      range.setStart(textNodeOf(marked.start.run), 0);
    }
    if (marked.end.run === null) {
      range.setEnd(marked.end.paragraph, 0);
    } else {
      var end = textNodeOf(marked.end.run);
      range.setEnd(end, end.data.length);
    }
    selectSource(range);
  }

  /// The offset into @p run's text that (@p container, @p offset) names. The
  /// browser counts characters inside a text node and children inside an
  /// element, either of which may sit under a nested wrapper.
  function offsetInRun(run, container, offset) {
    var counted = 0;
    if (container.nodeType === 1) {
      var child = container.firstChild;
      for (var i = 0; i < offset && child !== null; ++i) {
        counted += child.textContent.length;
        child = child.nextSibling;
      }
    } else {
      counted = offset;
    }
    for (var node = container; node !== run; node = node.parentNode) {
      for (
        var previous = node.previousSibling;
        previous !== null;
        previous = previous.previousSibling
      ) {
        counted += previous.textContent.length;
      }
    }
    return counted;
  }

  /// Where an edit lands, in the terms an operation is written in: a run and
  /// an offset into its text. Null outside every run and every paragraph. A
  /// point in a field is the field's edge on the @p side of the range, `"end"`
  /// or the start.
  function placeOf(container, offset, side) {
    var field = fieldOf(container);
    if (field !== null) {
      container = field.parentNode;
      offset = Array.prototype.indexOf.call(container.childNodes, field);
      if (side === "end") {
        offset += 1;
      }
    }
    var run = runOf(container);
    if (run !== null) {
      return {
        run: run,
        offset: offsetInRun(run, container, offset),
        paragraph: paragraphOf(run),
      };
    }

    var paragraph = paragraphOf(container);
    if (paragraph === null) {
      return null;
    }
    var runs = runsOf(paragraph);
    if (runs.length === 0 && !holdsField(gapOf(paragraph, null, null))) {
      return { run: null, offset: 0, paragraph: paragraph };
    }
    var point = pointAt(container, offset, paragraph);
    var before = null;
    var after = null;
    for (var i = 0; i < runs.length; ++i) {
      if (point.comparePoint(runs[i], 0) < 0) {
        before = runs[i];
      } else {
        after = runs[i];
        break;
      }
    }
    // between the runs: the end of the run before, else the start of the run
    // after, where nothing but wrappers and the line box lies between; past
    // everything, the paragraph's end, where a new run goes. A point farther
    // from every run names no place an operation can.
    if (before !== null) {
      point.setStartAfter(before);
      if (!holdsContent(point)) {
        return {
          run: before,
          offset: before.textContent.length,
          paragraph: paragraph,
        };
      }
      point.collapse(false);
    }
    if (after !== null) {
      point.setEndBefore(after);
      if (!holdsContent(point)) {
        return { run: after, offset: 0, paragraph: paragraph };
      }
      point.collapse(true);
    }
    point.setEnd(paragraph, paragraph.childNodes.length);
    return holdsContent(point)
      ? null
      : { run: null, offset: 0, paragraph: paragraph };
  }

  /// (@p container, @p offset) in @p paragraph as a collapsed range. Chrome
  /// states a point inside a picture, which stands for its edge.
  function pointAt(container, offset, paragraph) {
    var point = document.createRange();
    point.setStart(container, offset);
    var picture = pictureOf(container, paragraph);
    if (picture !== null) {
      var lead = document.createRange();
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

  /// @p range as the paragraph boundary it alone covers: from past all one
  /// paragraph holds to before all the next holds, as Chrome states a delete
  /// key there. Null for any other range.
  function boundaryOf(range) {
    var from = paragraphOf(range.startContainer);
    var to = paragraphOf(range.endContainer);
    if (
      from === null ||
      to === null ||
      from.hidden ||
      paragraphAfter(from) !== to
    ) {
      return null;
    }
    var tail = pointAt(range.startContainer, range.startOffset, from);
    tail.setEnd(from, from.childNodes.length);
    var head = pointAt(range.endContainer, range.endOffset, to);
    head.setStart(to, 0);
    if (holdsContent(tail) || holdsContent(head)) {
      return null;
    }
    return boundaryBetween(from, to);
  }

  /// Whether @p paragraph shows nothing but its marker and line box.
  function showsNothing(paragraph) {
    var all = gapOf(paragraph, null, null);
    return (
      !holdsContent(all) && all.cloneContents().querySelector("img") === null
    );
  }

  /// Whether nothing shows in @p paragraph ahead of the caret, which is in it
  /// and not in a run.
  function leadsNothing(paragraph) {
    var selection = window.getSelection();
    if (
      selection.rangeCount === 0 ||
      !paragraph.contains(selection.focusNode)
    ) {
      return showsNothing(paragraph);
    }
    var ahead = document.createRange();
    ahead.setStart(paragraph, 0);
    ahead.setEnd(selection.focusNode, selection.focusOffset);
    return (
      !holdsContent(ahead) &&
      ahead.cloneContents().querySelector("img") === null
    );
  }

  /// The boundary between the paragraph @p from and the next, @p to. Either
  /// may hold no run where it shows nothing, as Enter at a paragraph's end
  /// leaves one; null where one holds content no run carries.
  function boundaryBetween(from, to) {
    var last = runsOf(from).pop();
    var first = runsOf(to)[0];
    if (
      (last === undefined && !showsNothing(from)) ||
      (first === undefined && !showsNothing(to))
    ) {
      return null;
    }
    return boundary(
      { run: last === undefined ? null : last, paragraph: from },
      { run: first === undefined ? null : first, paragraph: to },
    );
  }

  /// The picture in @p paragraph that @p node sits in, or null.
  function pictureOf(node, paragraph) {
    var element = node.nodeType === 1 ? node : node.parentElement;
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
  function gapOf(paragraph, before, after) {
    var gap = document.createRange();
    if (before === null) {
      gap.setStart(paragraph, 0);
    } else {
      gap.setStartAfter(before);
    }
    if (after === null) {
      gap.setEnd(paragraph, paragraph.childNodes.length);
    } else {
      gap.setEndBefore(after);
    }
    return gap;
  }

  /// What lies between @p run and the run beside it on the @p direction side,
  /// or its paragraph's edge where it is the last that way.
  function besideOf(run, direction) {
    var paragraph = paragraphOf(run);
    var runs = runsOf(paragraph);
    var next = runs[runs.indexOf(run) + direction];
    return direction < 0
      ? gapOf(paragraph, next === undefined ? null : next, run)
      : gapOf(paragraph, run, next === undefined ? null : next);
  }

  /// @p range's contents, without what matches @p selector.
  function contentsOf(range, selector) {
    var fragment = range.cloneContents();
    var dropped = fragment.querySelectorAll(selector);
    for (var i = 0; i < dropped.length; ++i) {
      dropped[i].parentNode.removeChild(dropped[i]);
    }
    return fragment;
  }

  /// Whether @p range holds a field, whole or in part.
  function holdsField(range) {
    return range.cloneContents().querySelector(FIELD) !== null;
  }

  /// Whether @p range holds what a caret does not pass silently: text, a
  /// field, something addressed such as a picture, or a line break. A marker,
  /// a line over the text and the line box a paragraph ends with do not count.
  function holdsContent(range) {
    var fragment = contentsOf(range, MARKER + "," + LINE);
    if (
      /\S/.test(fragment.textContent) ||
      fragment.querySelector(FIELD + ",[data-odr-id]:not(x-s:empty)") !== null
    ) {
      return true;
    }
    var paragraph = paragraphOf(range.commonAncestorContainer);
    var breaks = paragraph === null ? [] : paragraph.querySelectorAll("br");
    for (var i = 0; i < breaks.length; ++i) {
      var line = breaks[i];
      if (line !== paragraph.lastChild && range.intersectsNode(line)) {
        return true;
      }
    }
    return false;
  }

  /// What lies between the places @p start and @p end; one without a run is
  /// its paragraph's edge.
  function rangeBetween(start, end) {
    var between = document.createRange();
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

  /// The range an event states, or the selection where it states none - which
  /// is what a browser lacking `getTargetRanges` leaves us.
  function rangeOf(event) {
    var ranges =
      typeof event.getTargetRanges === "function"
        ? event.getTargetRanges()
        : [];
    var range = ranges.length === 1 ? ranges[0] : undefined;
    if (range === undefined) {
      var selection = window.getSelection();
      if (selection === null || selection.rangeCount === 0) {
        return null;
      }
      range = selection.getRangeAt(0);
    }
    var view = viewAdapter();
    if (view) {
      range = view.inputRange(range);
      if (!range) return null;
    }
    var joined = boundaryOf(range);
    if (joined !== null) {
      return joined;
    }
    var start = placeOf(range.startContainer, range.startOffset, "start");
    var end = placeOf(range.endContainer, range.endOffset, "end");
    var lineBreak = lineBreakIn(range);
    if (lineBreak !== null) {
      var beside = start !== null ? start : end;
      return beside === null ? null : takingBreak(beside, lineBreak);
    }
    if (start === null || end === null) {
      return null;
    }
    var shown = shownStart(start, end);
    return { start: shown, end: samePlace(start, end) ? shown : end };
  }

  /// @p start, or where it lies in text the document hides, the next run that
  /// shows, up to @p end: what is typed there would not show.
  function shownStart(start, end) {
    if (start.run === null || !start.run.hidden) {
      return start;
    }
    var runs = runsOf(start.paragraph);
    var at = runs.indexOf(start.run);
    if (samePlace(start, end)) {
      var shows = function (run) {
        return !run.hidden;
      };
      var next = runs.slice(at).find(shows);
      if (next !== undefined) {
        return { run: next, offset: 0, paragraph: start.paragraph };
      }
      var last = runs.slice(0, at).filter(shows).pop();
      return last === undefined
        ? start
        : {
            run: last,
            offset: last.textContent.length,
            paragraph: start.paragraph,
          };
    }
    var step = start;
    while (step !== null && step.run.hidden && step.run !== end.run) {
      step = runAfter(step.run);
    }
    return step === null || step.run.hidden
      ? start
      : { run: step.run, offset: 0, paragraph: step.paragraph };
  }

  /// The line break @p stated covers with nothing else a reader sees, as
  /// Chrome states a delete key beside one; else null.
  function lineBreakIn(stated) {
    // an event states a `StaticRange`, which cannot clone what it covers
    var range = document.createRange();
    range.setStart(stated.startContainer, stated.startOffset);
    range.setEnd(stated.endContainer, stated.endOffset);
    var paragraph = paragraphOf(range.commonAncestorContainer);
    if (paragraph === null || range.collapsed) {
      return null;
    }
    var fragment = range.cloneContents();
    if (fragment.textContent !== "") {
      return null;
    }
    // a run the range only touches comes along as an empty copy
    var shown = Array.prototype.filter.call(
      fragment.querySelectorAll("[data-odr-id],img," + FIELD),
      function (element) {
        return element.nodeName !== "X-S" || element.textContent !== "";
      },
    );
    if (shown.length !== 1 || shown[0].nodeName !== "BR") {
      return null;
    }
    return breaksOf(paragraph).filter(function (lineBreak) {
      return range.intersectsNode(lineBreak);
    })[0];
  }

  // The text a range reaches over: a run, a wrapper around one, a paragraph of
  // them, and the line box.
  var reachable = { "X-S": 1, A: 1, "X-P": 1, BR: 1, WBR: 1 };

  /// Whether a range can take @p element away whole: it carries an address, so
  /// `removeElement` can name it, and holds no run to orphan. A picture is one,
  /// and a comment, whose text no range from outside reaches; a text box is
  /// not.
  function removableWhole(element) {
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
  function coversOnlyText(start, end) {
    var fragment = rangeBetween(start, end).cloneContents();
    var nodes = fragment.querySelectorAll("*");
    for (var i = 0; i < nodes.length; ++i) {
      if (!reaches(nodes[i], fragment)) {
        return false;
      }
    }
    return true;
  }

  /// Whether @p element is text, or sits in something taken away whole.
  function reaches(element, fragment) {
    if (reachable[element.tagName] === 1 || isListBox(element)) {
      return true;
    }
    for (var at = element; at !== null && at !== fragment; at = at.parentNode) {
      if (removableWhole(at)) {
        return true;
      }
    }
    return false;
  }

  /// The paragraphs strictly between @p first and @p last, or null where
  /// something that is not a paragraph lies between them - a table, or a
  /// drawing anchored beside them rather than inside one.
  function paragraphsBetween(first, last) {
    var result = [];
    for (var at = paragraphAfter(first); at !== last; at = paragraphAfter(at)) {
      if (at === null || at.getAttribute("data-odr-id") === null) {
        return null;
      }
      result.push(at);
    }
    return result;
  }

  function runAfter(run) {
    var paragraph = paragraphOf(run);
    var runs = runsOf(paragraph);
    var at = runs.indexOf(run);
    if (at + 1 < runs.length) {
      return { run: runs[at + 1], paragraph: paragraph };
    }
    var next = paragraphAfter(paragraph);
    if (next === null) {
      return null;
    }
    var after = runsOf(next);
    return after.length === 0 ? null : { run: after[0], paragraph: next };
  }

  /// @p place with the line break or picture @p lineBreak for a delete key to
  /// take.
  function takingBreak(place, lineBreak) {
    return { start: place, end: place, lineBreak: lineBreak };
  }

  /// The paragraph boundary between the last run @p from of one paragraph and
  /// the first run @p to of the next, which a delete key takes alone: what
  /// either paragraph holds beside it, a picture too, moves with the merge.
  function boundary(from, to) {
    return {
      start: {
        run: from.run,
        offset: from.run === null ? 0 : from.run.textContent.length,
        paragraph: from.paragraph,
      },
      end: { run: to.run, offset: 0, paragraph: to.paragraph },
      boundary: true,
    };
  }

  /// The object @p range holds and nothing else: a picture, a frame on a
  /// slide or a table, which takes along the frame it is all of, as
  /// `Document::remove` does; null for any other range.
  function wholeIn(range) {
    var picture = shared.frameOf(range);
    if (picture !== null) {
      return picture;
    }
    var node = range.startContainer;
    var element = node.childNodes[range.startOffset];
    if (
      range.endContainer !== node ||
      range.endOffset !== range.startOffset + 1 ||
      element === undefined ||
      element.nodeType !== 1 ||
      element.getAttribute("data-odr-id") === null ||
      element.tagName === "X-S" ||
      element.tagName === "X-P" ||
      (element.tagName === "A" && element.querySelector("x-s") !== null)
    ) {
      return null;
    }
    var frame = element.parentElement;
    var held = Array.prototype.filter.call(frame.children, function (child) {
      return child !== shared.handles;
    });
    return frame.getAttribute("data-odr-id") !== null &&
      frame.tagName !== "X-P" &&
      held.length === 1
      ? frame
      : element;
  }

  /// What the local selection holds whole, null for none.
  function selectedWhole() {
    var selection = window.getSelection();
    if (selection === null || selection.isCollapsed) {
      return null;
    }
    var view = viewAdapter();
    var range = selection.getRangeAt(0);
    range = view ? view.inputRange(range) : range;
    return range ? wholeIn(range) : null;
  }

  /// Selects @p element whole, so Delete takes it away.
  function selectWhole(element) {
    var view = viewAdapter();
    if (view) {
      view.selectWhole(element);
      return;
    }
    var range = document.createRange();
    range.selectNode(element);
    window.getSelection().removeAllRanges();
    window.getSelection().addRange(range);
  }

  /// The element the selection starts in that matches @p selector, null for
  /// none in the document.
  function selectedIn(selector) {
    var selection = window.getSelection();
    var node = selection === null ? null : selection.anchorNode;
    var view = viewAdapter();
    if (view && node !== null) {
      var point = view.sourceBoundary(
        view.sourcePoint(node, selection.anchorOffset),
      );
      node = point && point[0];
    }
    var element =
      node === null || node.nodeType === 1 ? node : node.parentElement;
    var found = element === null ? null : element.closest(selector);
    return found !== null && root.contains(found) ? found : null;
  }

  Object.assign(shared, {
    isCollapsed: isCollapsed,
    samePlace: samePlace,
    pointIn: pointIn,
    placeCaret: placeCaret,
    selectRange: selectRange,
    placeOf: placeOf,
    showsNothing: showsNothing,
    leadsNothing: leadsNothing,
    boundaryBetween: boundaryBetween,
    pictureOf: pictureOf,
    gapOf: gapOf,
    besideOf: besideOf,
    contentsOf: contentsOf,
    holdsField: holdsField,
    holdsContent: holdsContent,
    rangeBetween: rangeBetween,
    rangeOf: rangeOf,
    removableWhole: removableWhole,
    coversOnlyText: coversOnlyText,
    paragraphsBetween: paragraphsBetween,
    runAfter: runAfter,
    takingBreak: takingBreak,
    boundary: boundary,
    wholeIn: wholeIn,
    selectedWhole: selectedWhole,
    selectWhole: selectWhole,
    selectedIn: selectedIn,
  });
})();
