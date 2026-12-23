// Slides, tables, pictures and comments, the selections of the other
// participants, and what the editor offers `odr.editing`.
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
  var withView = shared.withView;
  var plainView = shared.plainView;
  var selectSource = shared.selectSource;
  var idOf = shared.idOf;
  var pageIdOf = shared.pageIdOf;
  var paragraphOf = shared.paragraphOf;
  var runsOf = shared.runsOf;
  var addressed = shared.addressed;
  var offers = shared.offers;
  var pixels = shared.pixels;
  var centimetres = shared.centimetres;
  var outOfScope = shared.outOfScope;
  var refuse = shared.refuse;
  var FIXED_LENGTH = shared.FIXED_LENGTH;
  var pages = shared.pages;
  var selectedPage = shared.selectedPage;

  // of `caret.js`
  var isCollapsed = shared.isCollapsed;
  var placeOf = shared.placeOf;
  var leadsNothing = shared.leadsNothing;
  var gapOf = shared.gapOf;
  var holdsContent = shared.holdsContent;
  var rangeOf = shared.rangeOf;
  var removableWhole = shared.removableWhole;
  var wholeIn = shared.wholeIn;
  var selectWhole = shared.selectWhole;
  var selectedIn = shared.selectedIn;

  // of `lists.js`
  var listOf = shared.listOf;

  // of `steps.js`
  var byId = shared.byId;
  var insertImage = shared.insertImage;
  var insertAnnotation = shared.insertAnnotation;
  var placeImage = shared.placeImage;
  var insertStroke = shared.insertStroke;
  var removeElement = shared.removeElement;
  var slideTemplates = shared.slideTemplates;
  var slideInsertion = shared.slideInsertion;
  var slideRemoval = shared.slideRemoval;
  var slideMove = shared.slideMove;
  var textBoxInsertion = shared.textBoxInsertion;

  // of `tables.js`
  var insertTableBefore = shared.insertTableBefore;
  var tableGrid = shared.tableGrid;
  var insertRowsAt = shared.insertRowsAt;
  var insertColumnsAt = shared.insertColumnsAt;
  var deleteCellsAt = shared.deleteCellsAt;

  // of `session.js`
  var done = shared.done;
  var undone = shared.undone;
  var perform = shared.perform;
  var takeBack = shared.takeBack;
  var applyAgain = shared.applyAgain;
  var sent = shared.sent;
  var applyRemote = shared.applyRemote;
  var inverseOf = shared.inverseOf;
  var redoOf = shared.redoOf;
  var operations = shared.operations;

  // of `format.js`
  var properties = shared.properties;
  var paragraphKeys = shared.paragraphKeys;
  var paragraphsAt = shared.paragraphsAt;
  var dropPending = shared.dropPending;
  var format = shared.format;
  var shiftIndent = shared.shiftIndent;
  var toggle = shared.toggle;
  var reportSelection = shared.reportSelection;
  var modelOf = shared.modelOf;
  var markSelectedFrame = shared.markSelectedFrame;
  var markActiveFrame = shared.markActiveFrame;
  var markFrames = shared.markFrames;

  // of `input.js`
  var splitAt = shared.splitAt;
  var insertAt = shared.insertAt;
  var restore = shared.restore;
  var finishComposition = shared.finishComposition;
  var recordWritten = shared.recordWritten;

  // -------------------------------------------------------------- structure

  /// What holds the text of a text document, or null.
  function textRoot() {
    return document.querySelector("[data-odr-pagination]");
  }

  /// The paragraph shown in @p text a line drawn from @p event on hangs on:
  /// the nearest one, not of a comment or a text box, nor one that goes on from
  /// the page before: a line is placed from where its paragraph starts.
  function nearestParagraph(text, event) {
    var view = viewAdapter();
    var nearest = null;
    var least = Infinity;
    text
      .querySelectorAll(view ? "x-p[data-odr-source-id]" : "x-p[data-odr-id]")
      .forEach(function (paragraph) {
        var box = paragraph.getBoundingClientRect();
        if (
          box.height === 0 ||
          paragraph.closest("aside,.odr-text-frame") !== null ||
          (view && view.mapping(paragraph).start > 0)
        ) {
          return;
        }
        var away = Math.hypot(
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
  function inView(page) {
    if (page.getClientRects().length === 0) {
      return false;
    }
    var box = odr.getViewportRect
      ? odr.getViewportRect(page)
      : page.getBoundingClientRect();
    return box.bottom > 0 && box.top < window.innerHeight;
  }

  /// The page a gesture without one takes: the selected one, else the current
  /// one. A selection can stay behind on a slide the reader scrolled away
  /// from, or that `single` no longer shows.
  function gesturePage() {
    var selected = selectedPage();
    if (selected !== null && inView(selected)) {
      return selected;
    }
    var index = typeof odr.getPage === "function" ? odr.getPage() : null;
    return (index === null ? selected : pages()[index]) || null;
  }

  /// A box in the middle of @p page, two thirds as wide.
  function defaultBox(page) {
    var style = getComputedStyle(page);
    var width = parseFloat(style.width);
    var height = parseFloat(style.height);
    var boxWidth = (width * 2) / 3;
    var boxHeight = Math.min(height / 4, 96);
    function cm(pixels) {
      return Math.round((pixels / 96) * 254) / 100 + "cm";
    }
    return {
      x: cm((width - boxWidth) / 2),
      y: cm((height - boxHeight) / 2),
      width: cm(boxWidth),
      height: cm(boxHeight),
    };
  }

  /// Puts the caret into the first paragraph of @p element, if it holds one.
  function caretInto(element) {
    var paragraph = element.querySelector("x-p[data-odr-id]");
    if (paragraph !== null) {
      restore({ run: null, paragraph: paragraph, offset: 0 });
    }
  }

  /// Whether a structural edit may go ahead; @p insert names what it puts
  /// in, which the file has to take.
  function structureAllowed(detail, insert) {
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
  function insertSlide(request) {
    var layout = request.layout === undefined ? 0 : request.layout;
    var detail = { layout: layout };
    if (!structureAllowed(detail)) {
      return false;
    }
    var all = pages();
    var selected = gesturePage();
    var index =
      request.index !== undefined
        ? request.index
        : selected !== null
          ? all.indexOf(selected) + 1
          : all.length;
    var template = slideTemplates()[layout];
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

    shared.gesture += 1;
    var slide = perform(slideInsertion(index, layout)).slide;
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
  function slideOf(request) {
    if (slideTemplates().length === 0) {
      return null;
    }
    var slide =
      request.page === undefined ? gesturePage() : pages()[request.page];
    return slide === undefined ? null : slide;
  }

  /// Removes the @p page -th slide, else `gesturePage`.
  function removeSlide(request) {
    var detail = { page: request.page === undefined ? null : request.page };
    if (!structureAllowed(detail)) {
      return false;
    }
    var slide = slideOf(request);
    if (slide === null) {
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    if (pages().length === 1) {
      odr.editing.refuse("lastPage", detail);
      return false;
    }

    shared.gesture += 1;
    var neighbour = slide.nextElementSibling || slide.previousElementSibling;
    perform(slideRemoval(slide));
    if (neighbour !== null && neighbour.hasAttribute("data-odr-page")) {
      caretInto(neighbour);
    }
    return true;
  }

  /// The index of the slide a gesture without one takes; null for none.
  function currentSlide() {
    var slide = slideOf({});
    return slide === null ? null : pages().indexOf(slide);
  }

  /// Puts the @p page -th slide, else `gesturePage`, at @p index among the
  /// slides, counted after the move, or @p by places from where it is.
  function moveSlide(request) {
    var detail = {
      page: request.page === undefined ? null : request.page,
      index: request.index === undefined ? null : request.index,
    };
    if (request.by !== undefined) {
      detail.by = request.by;
    }
    if (!structureAllowed(detail)) {
      return false;
    }
    var slide = slideOf(request);
    var all = pages();
    var from = all.indexOf(slide);
    var index = request.by === undefined ? request.index : from + request.by;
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

    shared.gesture += 1;
    perform(slideMove(slide, index));
    // under a single-page layout, the slide becomes the one shown
    if (odr.chunks !== undefined) {
      odr.chunks.show(slide);
    }
    slide.scrollIntoView({ block: "nearest" });
    // the next gesture is the same slide's, also where it has no text
    window.getSelection().collapse(slide, 0);
    caretInto(slide);
    return true;
  }

  /// A text box on the @p page -th page, else `gesturePage`, at @p x and @p y
  /// and @p width by @p height, each a CSS length in a fixed unit; without any
  /// of the four, `defaultBox`.
  function insertTextBox(request) {
    var detail = { page: request.page === undefined ? null : request.page };
    if (!structureAllowed(detail)) {
      return false;
    }
    var page =
      request.page === undefined ? gesturePage() : pages()[request.page];
    var template = document.querySelector("template.odr-text-box-template");
    var placed = ["x", "y", "width", "height"].some(function (key) {
      return request[key] !== undefined;
    });
    var box = placed || !page ? request : defaultBox(page);
    var lengths = [box.x, box.y, box.width, box.height];
    var valid =
      page !== null &&
      page !== undefined &&
      template !== null &&
      lengths.every(function (length) {
        return typeof length === "string" && FIXED_LENGTH.test(length);
      }) &&
      parseFloat(box.width) > 0 &&
      parseFloat(box.height) > 0;
    if (!valid) {
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }

    shared.gesture += 1;
    caretInto(perform(textBoxInsertion(page, box)).frame);
    return true;
  }

  // --------------------------------------------------------------- presence

  /// The DOM point (@p container, @p offset) as a selection travels:
  /// `{element, offset}`, a run and an offset into its text, or a paragraph
  /// that holds none. Null outside both.
  function addressOf(container, offset) {
    var view = viewAdapter();
    if (view) {
      var point = view.sourceBoundary(view.sourcePoint(container, offset));
      if (!point) {
        return null;
      }
      container = point[0];
      offset = point[1];
    }
    var place = placeOf(container, offset, "start");
    if (place === null) {
      return null;
    }
    return place.run !== null
      ? { element: idOf(place.run), offset: place.offset }
      : { element: idOf(place.paragraph), offset: 0 };
  }

  /// The picture or drawing @p range covers whole, with no text beside it;
  /// null for any other range.
  function frameOf(range) {
    var fragment = range.cloneContents();
    if (fragment.textContent !== "") {
      return null;
    }
    // the edges of the runs and paragraphs around it are cloned too
    var whole = Array.prototype.filter.call(
      fragment.querySelectorAll("[data-odr-id]"),
      function (element) {
        return element.tagName !== "X-S" && element.tagName !== "X-P";
      },
    );
    if (
      whole.length === 0 ||
      !whole.every(function (element) {
        return whole[0].contains(element);
      })
    ) {
      return null;
    }
    var frame = addressed(whole[0].getAttribute("data-odr-id"));
    return frame !== null && removableWhole(frame) ? frame : null;
  }

  /// Removes @p element, which the selection holds whole.
  function removeWhole(element) {
    shared.gesture += 1;
    if (!odr.editing.isEnabled()) {
      refuse(null, "readOnly", null);
      return false;
    }
    if (odr.editing.scope() === "paragraph") {
      refuse(null, "outOfScope", null);
      return false;
    }
    var parent = element.parentNode;
    var index = Array.prototype.indexOf.call(parent.childNodes, element);
    var beside = placeBeside(element);
    perform(removeElement(element));
    if (beside !== null) {
      restore(beside);
    } else if (viewAdapter() && paragraphOf(parent) === null) {
      // the pages show no place outside every paragraph
      window.getSelection().removeAllRanges();
    } else {
      var caret = document.createRange();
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
  function placeBeside(element) {
    var flow = element.closest(".odr-page-body, .odr-text-flow");
    if (flow === null || paragraphOf(element.parentNode) !== null) {
      return null;
    }
    var before = null;
    var paragraphs = flow.querySelectorAll("x-p[data-odr-id]");
    for (var i = 0; i < paragraphs.length; ++i) {
      var paragraph = paragraphs[i];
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
        return { run: null, offset: 0, paragraph: paragraph };
      }
      before = paragraph;
    }
    if (before === null) {
      return null;
    }
    var last = runsOf(before).pop();
    return last === undefined
      ? { run: null, offset: 0, paragraph: before }
      : { run: last, offset: last.textContent.length, paragraph: before };
  }

  /// Removes the table the caret is in, with the frame it is all of.
  function removeTable() {
    finishComposition();
    return withView(function () {
      recordWritten();
      var table = selectedIn("table[data-odr-id]");
      if (table === null) {
        refuse(null, "range", null);
        return false;
      }
      var range = document.createRange();
      range.selectNode(table);
      return removeWhole(wholeIn(range));
    });
  }

  var IMAGE_TYPES = ["image/png", "image/jpeg", "image/gif"];
  /// 10 MiB, base64-encoded, as core takes it
  var IMAGE_DATA_LIMIT = Math.floor((10 * 1024 * 1024) / 3) * 4;

  /// A picture of @p request `{data, type, width, height}`, `data` base64 and
  /// the lengths CSS in a fixed unit: in a document of pages, on the
  /// `page`-th or `gesturePage`, at `x` and `y` or in its middle; in text, at
  /// the caret, in place of what it covers.
  function insertPicture(request) {
    var detail = { type: request.type === undefined ? null : request.type };
    if (!structureAllowed(detail, "picture")) {
      return false;
    }
    var valid =
      typeof request.data === "string" &&
      request.data !== "" &&
      request.data.length <= IMAGE_DATA_LIMIT &&
      IMAGE_TYPES.indexOf(request.type) !== -1 &&
      [request.width, request.height].every(function (length) {
        return typeof length === "string" && FIXED_LENGTH.test(length);
      }) &&
      parseFloat(request.width) > 0 &&
      parseFloat(request.height) > 0;
    if (!valid) {
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    var image = {
      data: request.data,
      type: request.type,
      width: request.width,
      height: request.height,
    };

    if (request.page !== undefined || pages().length > 0) {
      var page =
        request.page === undefined ? gesturePage() : pages()[request.page];
      if (page === null || page === undefined) {
        odr.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      // in the middle of the page by default
      var centred = function (side) {
        var free =
          parseFloat(getComputedStyle(page)[side]) - pixels(image[side], 0);
        return centimetres(Math.max(free / 2, 0));
      };
      image.x = request.x === undefined ? centred("width") : request.x;
      image.y = request.y === undefined ? centred("height") : request.y;
      if (
        ![image.x, image.y].every(function (length) {
          return typeof length === "string" && FIXED_LENGTH.test(length);
        })
      ) {
        odr.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      shared.gesture += 1;
      var placed = perform(placeImage(page, image));
      selectWhole(placed.element);
      return true;
    }

    var at = rangeOf({});
    if (at === null || outOfScope(at)) {
      refuse(null, at === null ? "range" : "outOfScope", at);
      return false;
    }
    shared.gesture += 1;
    var caret = insertAt(at, function (anchor, where) {
      return insertImage(anchor, where, image);
    });
    if (caret === null) {
      refuse(null, "range", at);
      return false;
    }
    restore(caret);
    return true;
  }

  /// The caret after what @p at covers. An end at the start of a later
  /// paragraph, as a triple click leaves it, covers none of that one.
  function caretAfter(at) {
    var end = at.end;
    var first = runsOf(end.paragraph)[0];
    var opens =
      first === undefined ||
      (end.run === first &&
        end.offset === 0 &&
        !holdsContent(gapOf(end.paragraph, null, first)));
    var paragraphs = opens ? paragraphsAt(at) : null;
    if (paragraphs !== null && paragraphs.length > 1) {
      // no run is the paragraph's end, past a picture that closes it
      end = {
        run: null,
        offset: 0,
        paragraph: paragraphs[paragraphs.length - 2],
      };
    }
    return { start: end, end: end };
  }

  /// A comment of @p request `{text, author}` at the caret, or after what is
  /// selected, dated now; text pages only.
  function insertComment(request) {
    var detail = {};
    if (!structureAllowed(detail, "comment")) {
      return false;
    }
    var text = request.text === undefined ? "" : request.text;
    var author = request.author === undefined ? "" : request.author;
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
    var at = rangeOf({});
    if (at === null || outOfScope(at)) {
      refuse(null, at === null ? "range" : "outOfScope", at);
      return false;
    }
    var note = {
      author: author,
      date: new Date().toISOString().slice(0, 19) + "Z",
      text: text,
    };
    shared.gesture += 1;
    var caret = insertAt(caretAfter(at), function (anchor, where) {
      return insertAnnotation(anchor, where, note);
    });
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
  function tableGesture(rows, inserts, request) {
    finishComposition();
    return withView(function () {
      recordWritten();
      request = request || {};
      var count = request.count === undefined ? 1 : request.count;
      var detail = { rows: rows, count: count };
      if (!structureAllowed(detail, "table")) {
        return false;
      }
      var at = rangeOf({});
      var paragraph = at === null ? null : at.start.paragraph;
      var cell = paragraph === null ? null : paragraph.closest("td");
      var table = cell === null ? null : cell.closest("table");
      var grid =
        table === null ||
        !table.hasAttribute("data-odr-id") ||
        table.closest("[data-odr-page]") !== null
          ? null
          : tableGrid(table);
      var limit = rows ? 1000 : 63;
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
      var row = null;
      var column = null;
      grid.forEach(function (line, r) {
        line.forEach(function (owner, c) {
          if (row === null && owner.cell === cell) {
            row = r;
            column = c;
          }
        });
      });
      var start = rows ? row : column;
      var span = rows ? cell.rowSpan : cell.colSpan;
      var step = inserts
        ? (rows ? insertRowsAt : insertColumnsAt)(
            table,
            request.after ? start + span : start,
            count,
          )
        : deleteCellsAt(table, rows, start, span);
      if (step === null) {
        odr.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      shared.gesture += 1;
      perform(step);
      var made = step.ops[0].paragraphs;
      var landing = null;
      if (!inserts) {
        grid = tableGrid(table);
        landing =
          grid[Math.min(row, grid.length - 1)][
            Math.min(column, grid[0].length - 1)
          ].cell.querySelector("x-p");
      } else {
        landing = made.length > 0 ? byId(made[0]) : cell.querySelector("x-p");
      }
      restore({ paragraph: landing, run: null, offset: 0 });
      return true;
    });
  }

  /// A table of @p request `{rows, columns}` (2 by 2) at the caret, as Word
  /// puts one: before the paragraph the caret opens, else before the half a
  /// split there leaves after it; the caret goes into its first cell. Only
  /// the body takes one.
  function insertTable(request) {
    var rows = request.rows === undefined ? 2 : request.rows;
    var columns = request.columns === undefined ? 2 : request.columns;
    var detail = { rows: rows, columns: columns };
    if (!structureAllowed(detail, "table")) {
      return false;
    }
    var counts = [
      [rows, 1000],
      [columns, 63],
    ];
    var at = rangeOf({});
    var paragraph = at === null ? null : at.start.paragraph;
    if (
      !counts.every(function (count) {
        return (
          typeof count[0] === "number" &&
          count[0] === Math.floor(count[0]) &&
          count[0] >= 1 &&
          count[0] <= count[1]
        );
      }) ||
      paragraph === null ||
      listOf(paragraph) !== null ||
      paragraph.closest("td, [data-odr-page], .odr-text-frame") !== null
    ) {
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    shared.gesture += 1;
    var runs = runsOf(paragraph);
    var opens =
      isCollapsed(at) &&
      (at.start.run === null
        ? leadsNothing(paragraph)
        : at.start.run === runs[0] && at.start.offset === 0);
    var before = opens ? paragraph : null;
    if (before === null) {
      var split = splitAt(at);
      if (split === null) {
        refuse(null, "range", at);
        return false;
      }
      before = split.paragraph;
    }
    var made = perform(insertTableBefore(before, rows, columns));
    restore({
      paragraph: made.element.querySelector("x-p"),
      run: null,
      offset: 0,
    });
    return true;
  }

  /// The local selection in the text, or a frame, null for neither.
  function selectionInText(selection) {
    if (!selection.isCollapsed) {
      var view = viewAdapter();
      var range = view
        ? view.inputRange(selection.getRangeAt(0))
        : selection.getRangeAt(0);
      var frame = range ? wholeIn(range) : null;
      if (frame !== null) {
        return { frame: idOf(frame) };
      }
    }
    var anchor = addressOf(selection.anchorNode, selection.anchorOffset);
    var focus = addressOf(selection.focusNode, selection.focusOffset);
    return anchor === null || focus === null
      ? null
      : { ranges: [{ anchor: anchor, focus: focus }] };
  }

  /// The local selection as `collaborative-editing.md` presence item 2
  /// addresses it, with the slide it is on; null where it is in neither text
  /// nor a slide.
  function presence() {
    var selection = window.getSelection();
    if (selection === null || selection.anchorNode === null) {
      return null;
    }
    var found = selectionInText(selection);
    var page = selectedPage();
    if (page === null) {
      return found;
    }
    return Object.assign({ slide: pageIdOf(page) }, found);
  }

  /// The model's DOM point @p position names, null where the page lacks its
  /// element. A paragraph stands for the start of its first run.
  function pointOf(position) {
    var element = addressed(position.element);
    if (element === null) {
      return null;
    }
    var offset = position.offset;
    if (element.tagName === "X-P") {
      var first = runsOf(element)[0];
      if (first === undefined) {
        return [element, 0];
      }
      element = first;
      offset = 0;
    }
    var walker = document.createTreeWalker(element, NodeFilter.SHOW_TEXT);
    var last = null;
    while (walker.nextNode()) {
      var node = walker.currentNode;
      if (offset <= node.data.length) {
        return [node, offset];
      }
      offset -= node.data.length;
      last = node;
    }
    return last === null ? [element, 0] : [last, last.data.length];
  }

  /// Where @p position shows: in the pages a view projects, or the model.
  function shownPoint(position) {
    var point = pointOf(position);
    var view = viewAdapter();
    if (point === null || !view) {
      return point;
    }
    var node = point[0].nodeType === 1 ? point[0] : point[0].parentElement;
    var owner = node.closest("x-s[data-odr-id], x-p[data-odr-id]");
    return view.viewPoint({
      element: owner,
      offset: view.offsetIn(owner, point[0], point[1]),
    });
  }

  function collapsedAt(point) {
    var range = document.createRange();
    range.setStart(point[0], point[1]);
    return range;
  }

  /// What shows @p id: in the pages a view projects, every piece of it.
  function shownElements(id) {
    if (!viewAdapter()) {
      var element = addressed(id);
      return element === null ? [] : [element];
    }
    return Array.prototype.slice.call(
      document.querySelectorAll('[data-odr-source-id="' + String(id) + '"]'),
    );
  }

  /// The ranges, caret and outlined boxes @p selection shows now, for
  /// `odr.highlight`.
  function shownSelection(selection) {
    var ranges = [];
    var caret = null;
    if (selection.frame !== undefined) {
      var shown = shownElements(selection.frame);
      return {
        ranges: ranges,
        caret: caret,
        boxes: shown,
        target: shown[0] || addressed(selection.frame),
      };
    }
    if (selection.ranges === undefined) {
      // on a slide, but in none of its text
      var slide = document.querySelector(
        '[data-odr-page="' + String(selection.slide) + '"]',
      );
      return {
        ranges: ranges,
        caret: caret,
        boxes: slide === null ? [] : [slide],
        target: slide,
      };
    }
    selection.ranges.forEach(function (range) {
      var anchor = shownPoint(range.anchor);
      var focus = shownPoint(range.focus);
      if (anchor === null || focus === null) {
        return;
      }
      caret = collapsedAt(focus);
      var tinted = collapsedAt(anchor);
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
    var last = selection.ranges[selection.ranges.length - 1];
    var at = last === undefined ? null : pointOf(last.focus);
    if (caret === null && at !== null && viewAdapter()) {
      // a view lays its pages out from the start, so what it has not is below
      return { ranges: ranges, caret: caret, away: "bottom" };
    }
    var target =
      at === null ? null : at[0].nodeType === 1 ? at[0] : at[0].parentElement;
    return { ranges: ranges, caret: caret, target: target };
  }

  /// Whether position @p pair[0] comes before @p pair[1] in the text.
  function precedes(pair) {
    var first = pointOf(pair[0]);
    var second = pointOf(pair[1]);
    return (
      first !== null &&
      second !== null &&
      collapsedAt(first).comparePoint(second[0], second[1]) >= 0
    );
  }

  shared.startListening();
  odr.editing.attach({
    enable: function () {
      root.setAttribute("contenteditable", "true");
      markFrames();
      markActiveFrame();
    },
    disable: function () {
      finishComposition();
      dropPending();
      root.removeAttribute("contenteditable");
      markActiveFrame();
      markSelectedFrame();
    },
    operations: operations,
    connect: function (id) {
      shared.client = id;
      sent.clear();
      if (undone.length > 0) {
        undone.length = 0;
        // a host shows whether there is a redo
        odr.editing.changed();
      }
    },
    applyRemote: applyRemote,
    presence: presence,
    precedes: precedes,
    resolveSelection: shownSelection,
    /// Records what an open composition wrote, so it is a step of its own
    /// before the page takes an answer or another participant's edit.
    settle: function () {
      finishComposition();
      recordWritten();
    },
    disconnect: function () {
      sent.clear();
    },
    acknowledged: sent.acknowledged,
    rebase: sent.rebase,
    rollback: function (transactions) {
      dropPending();
      var taken = sent.rollback(transactions);
      markFrames();
      return taken;
    },
    formats: function () {
      return properties.concat(paragraphKeys).filter(function (key) {
        return offers("data-odr-formats", key);
      });
    },
    shiftIndent: shiftIndent,
    strokes: {
      offered: function () {
        return (
          odr.editing.scope() !== "paragraph" &&
          offers("data-odr-inserts", "stroke") &&
          (pages().length > 0 || textRoot() !== null)
        );
      },
      ready: function (detail) {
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
      layerAt: function (event) {
        var text = textRoot();
        if (text !== null) {
          var shown = viewAdapter()
            ? event.target.closest(".odr-pagination-page")
            : text;
          return shown === null || !text.contains(event.target)
            ? null
            : odr.editing.getTool() === "eraser"
              ? shown
              : nearestParagraph(shown, event);
        }
        var page = event.target.closest("[data-odr-page]");
        return pages().indexOf(page) === -1 ? null : page;
      },
      insert: function (layer, stroke) {
        var model = modelOf(layer);
        // another participant may have taken it meanwhile
        if (model === null || !model.isConnected) {
          return;
        }
        shared.gesture += 1;
        perform(insertStroke(model, stroke));
      },
      erase: function (frames) {
        shared.gesture += 1;
        // one after the other, or an undo would put one ahead of a neighbour
        // still gone; the view may show others after the first
        withView(function () {
          frames.map(modelOf).forEach(function (frame) {
            perform(removeElement(frame));
          });
        });
      },
    },
    supports: function (gesture) {
      if (gesture === "shiftIndent") {
        return (
          offers("data-odr-formats", "indent") ||
          offers("data-odr-formats", "level")
        );
      }
      var needs = {
        insertTextBox: "template.odr-text-box-template",
        insertSlide: "template.odr-slide-template",
        removeSlide: "template.odr-slide-template",
        moveSlide: "template.odr-slide-template",
      }[gesture];
      // what `data-odr-inserts` names it, null where every file takes it
      var inserts = {
        insertTable: "table",
        insertTableRow: "table",
        removeTableRow: "table",
        insertTableColumn: "table",
        removeTableColumn: "table",
        insertComment: "comment",
        insertImage: "picture",
        removeTable: null,
      }[gesture];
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
        (offers("data-odr-inserts", inserts) &&
          (inserts === "picture" || pages().length === 0))
      );
    },
    insertSlide: insertSlide,
    insertTextBox: insertTextBox,
    removeSlide: removeSlide,
    moveSlide: moveSlide,
    currentSlide: currentSlide,
    removeTable: removeTable,
    insertTable: function (request) {
      finishComposition();
      return withView(function () {
        recordWritten();
        return insertTable(request || {});
      });
    },
    insertTableRow: function (request) {
      return tableGesture(true, true, request);
    },
    removeTableRow: function () {
      return tableGesture(true, false, {});
    },
    insertTableColumn: function (request) {
      return tableGesture(false, true, request);
    },
    removeTableColumn: function () {
      return tableGesture(false, false, {});
    },
    insertImage: function (request) {
      finishComposition();
      return withView(function () {
        recordWritten();
        return insertPicture(request || {});
      });
    },
    insertComment: function (request) {
      finishComposition();
      return withView(function () {
        recordWritten();
        return insertComment(request || {});
      });
    },
    format: function (style) {
      finishComposition();
      return withView(function () {
        recordWritten();
        return format(style, rangeOf({}));
      });
    },
    toggle: function (property) {
      finishComposition();
      return withView(function () {
        recordWritten();
        return toggle(property, rangeOf({}));
      });
    },
    canUndo: function () {
      return done.length > 0;
    },
    canRedo: function () {
      return undone.length > 0;
    },
    undo: function () {
      finishComposition();
      return withView(function () {
        recordWritten();
        if (done.length === 0) {
          return false;
        }
        var taken = done[done.length - 1].gesture;
        var steps = [];
        for (
          var at = done.length - 1;
          at >= 0 && done[at].gesture === taken;
          --at
        ) {
          steps.unshift(done[at]);
        }
        var inverse = odr.editing.isConnected() ? inverseOf(steps) : [];
        if (inverse === null) {
          odr.editing.refuse("unsupportedEdit", null);
          return false;
        }
        while (done.length > 0 && done[done.length - 1].gesture === taken) {
          var step = done.pop();
          takeBack(step);
          undone.push(step);
        }
        sent.remember(odr.editing.submit(inverse), inverse, function () {
          for (var i = 0; i < steps.length; ++i) {
            applyAgain(steps[i]);
            undone.splice(undone.lastIndexOf(steps[i]), 1);
            done.push(steps[i]);
          }
        });
        var view = viewAdapter() || plainView;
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
    redo: function () {
      finishComposition();
      return withView(function () {
        recordWritten();
        if (undone.length === 0) {
          return false;
        }
        var given = undone[undone.length - 1].gesture;
        var steps = [];
        var at = undone.length - 1;
        for (; at >= 0 && undone[at].gesture === given; --at) {
          steps.push(undone[at]);
        }
        var again = odr.editing.isConnected() ? redoOf(steps) : [];
        if (again === null) {
          odr.editing.refuse("unsupportedEdit", null);
          return false;
        }
        while (
          undone.length > 0 &&
          undone[undone.length - 1].gesture === given
        ) {
          var step = undone.pop();
          applyAgain(step);
          done.push(step);
        }
        sent.remember(odr.editing.submit(again), again, function () {
          for (var i = steps.length - 1; i >= 0; --i) {
            takeBack(steps[i]);
            done.splice(done.lastIndexOf(steps[i]), 1);
            undone.push(steps[i]);
          }
        });
        (viewAdapter() || plainView).restore(step.selectionAfter);
        odr.editing.changed();
        markFrames();
        return true;
      });
    },
    committed: function () {
      finishComposition();
      dropPending();
      done.length = 0;
      undone.length = 0;
    },
  });

  Object.assign(shared, {
    frameOf: frameOf,
    removeWhole: removeWhole,
    tableGesture: tableGesture,
  });
})();
