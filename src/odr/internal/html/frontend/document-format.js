// The style of what is selected: reading it, changing it, and the frame boxes
// of a slide.
(function () {
  "use strict";

  var odr = window.odr;
  var shared = odr.documentEditor;
  if (shared === undefined) {
    return;
  }

  // of `document-model.js`
  var root = shared.root;
  var modelRoot = shared.modelRoot;
  var viewAdapter = shared.viewAdapter;
  var withView = shared.withView;
  var selectSource = shared.selectSource;
  var paragraphOf = shared.paragraphOf;
  var runsOf = shared.runsOf;
  var indentOf = shared.indentOf;
  var offers = shared.offers;
  var pixels = shared.pixels;
  var centimetres = shared.centimetres;
  var outOfScope = shared.outOfScope;
  var refuse = shared.refuse;
  var FIXED_LENGTH = shared.FIXED_LENGTH;
  var pages = shared.pages;
  var selectedPage = shared.selectedPage;

  // of `document-caret.js`
  var isCollapsed = shared.isCollapsed;
  var samePlace = shared.samePlace;
  var pointIn = shared.pointIn;
  var placeCaret = shared.placeCaret;
  var selectRange = shared.selectRange;
  var pictureOf = shared.pictureOf;
  var rangeOf = shared.rangeOf;
  var coversOnlyText = shared.coversOnlyText;
  var paragraphsBetween = shared.paragraphsBetween;
  var selectedWhole = shared.selectedWhole;
  var selectWhole = shared.selectWhole;
  var selectedIn = shared.selectedIn;

  // of `document-lists.js`
  var isOrdered = shared.isOrdered;
  var topListOf = shared.topListOf;
  var definitionOf = shared.definitionOf;
  var styleNameOf = shared.styleNameOf;
  var listOf = shared.listOf;
  var definitionFor = shared.definitionFor;
  var deepestFor = shared.deepestFor;
  var setParagraphList = shared.setParagraphList;
  var enterList = shared.enterList;
  var paragraphsOfList = shared.paragraphsOfList;
  var listStartOf = shared.listStartOf;
  var listLabelOf = shared.listLabelOf;
  var setListLabel = shared.setListLabel;
  var setListStart = shared.setListStart;

  // of `document-steps.js`
  var setRunText = shared.setRunText;
  var insertRun = shared.insertRun;
  var setRunStyle = shared.setRunStyle;
  var setParagraphStyle = shared.setParagraphStyle;
  var alignments = shared.alignments;
  var styleOf = shared.styleOf;
  var alignOf = shared.alignOf;
  var boxProperties = shared.boxProperties;
  var setFrameBox = shared.setFrameBox;
  var shownOf = shared.shownOf;

  // of `document-session.js`
  var perform = shared.perform;
  var merged = shared.merged;

  // ------------------------------------------------------------- formatting

  // the properties `setTextStyle` carries (`docs/design/document-editing.md`)
  var properties = [
    "bold",
    "italic",
    "underline",
    "strikethrough",
    "highlight",
    "color",
    "size",
    "font",
    "position",
  ];

  // the properties a toggle flips
  var toggles = ["bold", "italic", "underline", "strikethrough"];

  // the toggles that make a list, and the `list` each states
  var listTypes = { orderedList: "ordered", unorderedList: "unordered" };

  // the toggles that raise or lower the text, and the `position` each states
  var positions = { superscript: "super", subscript: "sub" };

  // the input types a chord raises, and the property each one toggles
  var toggling = {
    formatBold: "bold",
    formatItalic: "italic",
    formatUnderline: "underline",
    formatStrikeThrough: "strikethrough",
    formatSuperscript: "superscript",
    formatSubscript: "subscript",
  };

  // the input types an alignment chord raises, and the value each one states
  var aligning = {
    formatJustifyLeft: "left",
    formatJustifyCenter: "center",
    formatJustifyRight: "right",
    formatJustifyFull: "justify",
  };

  /// What @p runs agree on: a key per property with one value across them,
  /// and none where they differ.
  function summaryOf(runs) {
    var result = {};
    if (runs.length === 0) {
      return result;
    }
    var styles = [];
    for (var i = 0; i < runs.length; ++i) {
      styles.push(styleOf(runs[i]));
    }
    for (var p = 0; p < properties.length; ++p) {
      var key = properties[p];
      var agreed = true;
      for (var j = 1; j < styles.length && agreed; ++j) {
        agreed = styles[j][key] === styles[0][key];
      }
      if (agreed) {
        result[key] = styles[0][key];
      }
    }
    return result;
  }

  /// Every run of the view in document order.
  function allRuns() {
    return Array.prototype.slice.call(
      modelRoot().querySelectorAll("x-s[data-odr-id]"),
    );
  }

  function runsBetween(from, to) {
    var all = allRuns();
    var note = from.closest("x-annotation");
    return all
      .slice(all.indexOf(from), all.indexOf(to) + 1)
      .filter(function (run) {
        return run.closest("x-annotation") === note;
      });
  }

  var numberFormats = [
    "decimal",
    "decimal_zero",
    "letter_lower",
    "letter_upper",
    "roman_lower",
    "roman_upper",
  ];

  /// Whether @p label is `{format}` of a number format or `{bullet}` of a
  /// glyph.
  function knownLabel(label) {
    if (label === null || typeof label !== "object") {
      return false;
    }
    var keys = Object.keys(label);
    return (
      keys.length === 1 &&
      (keys[0] === "format"
        ? numberFormats.indexOf(label.format) !== -1
        : keys[0] === "bullet" &&
          typeof label.bullet === "string" &&
          label.bullet !== "")
    );
  }

  /// The kind of list a label of @p label marks.
  function kindOfLabel(label) {
    return label.bullet !== undefined ? "unordered" : "ordered";
  }

  /// The kind of list @p paragraph is in once @p style's list change applies,
  /// null where it is in none.
  function kindAfter(paragraph, style) {
    if (style.list !== undefined) {
      return style.list;
    }
    var label = listLabelOf(paragraph);
    return label === undefined ? null : kindOfLabel(label);
  }

  /// Whether @p style names only properties the wire carries and the file
  /// holds, and an `align` it knows.
  function knownStyle(style) {
    if (style === null || typeof style !== "object") {
      return false;
    }
    var any = false;
    for (var key in style) {
      if (Object.prototype.hasOwnProperty.call(style, key)) {
        if (!offers("data-odr-formats", key)) {
          return false;
        }
        if (key === "color" || key === "highlight") {
          if (
            style[key] !== null &&
            !(
              typeof style[key] === "string" &&
              /^#[0-9a-f]{6}$/i.test(style[key])
            )
          ) {
            return false;
          }
        } else if (key === "size") {
          if (
            !FIXED_LENGTH.test(style.size) ||
            !(parseFloat(style.size) > 0)
          ) {
            return false;
          }
        } else if (toggles.indexOf(key) !== -1) {
          if (typeof style[key] !== "boolean") {
            return false;
          }
        } else if (key === "align") {
          if (alignments.indexOf(style.align) === -1) {
            return false;
          }
        } else if (key === "indent") {
          if (
            !FIXED_LENGTH.test(style.indent) ||
            !(pixels(style.indent, -1) >= 0) ||
            pixels(style.indent, -1) > MAX_INDENT
          ) {
            return false;
          }
        } else if (key === "list") {
          if ([null, "ordered", "unordered"].indexOf(style.list) === -1) {
            return false;
          }
        } else if (key === "level") {
          if (!Number.isInteger(style.level) || style.level < 0) {
            return false;
          }
        } else if (key === "listStart") {
          if (
            style.listStart !== null &&
            !(Number.isInteger(style.listStart) && style.listStart > 0)
          ) {
            return false;
          }
        } else if (key === "listLabel") {
          if (!knownLabel(style.listLabel)) {
            return false;
          }
        } else if (key === "position") {
          if (["normal", "super", "sub"].indexOf(style.position) === -1) {
            return false;
          }
        } else if (key === "font") {
          if (typeof style.font !== "string" || style.font === "") {
            return false;
          }
        } else if (properties.indexOf(key) === -1) {
          return false;
        }
        any = true;
      }
    }
    return any;
  }

  // the keys of `format` that a paragraph takes rather than its runs
  var paragraphKeys = [
    "align",
    "indent",
    "list",
    "level",
    "listStart",
    "listLabel",
  ];

  /// The run keys of @p style, or null where it has none.
  function textKeysOf(style) {
    var result = null;
    for (var key in style) {
      if (
        Object.prototype.hasOwnProperty.call(style, key) &&
        paragraphKeys.indexOf(key) === -1
      ) {
        result = result || {};
        result[key] = style[key];
      }
    }
    return result;
  }

  /// The paragraphs @p at reaches, in document order; null where one between
  /// its ends cannot be named.
  function paragraphsAt(at) {
    var first = at.start.paragraph;
    var last = at.end.paragraph;
    if (first === null || last === null) {
      return null;
    }
    if (first === last) {
      return [first];
    }
    var between = paragraphsBetween(first, last);
    return between === null ? null : [first].concat(between, [last]);
  }

  /// A collapsed range grown to the word the caret sits in, as Word does;
  /// null at a word boundary. A range that is not collapsed is itself.
  function wordAround(at) {
    if (at.start.run !== at.end.run || at.start.offset !== at.end.offset) {
      return at;
    }
    var place = at.start;
    if (place.run === null) {
      return null;
    }
    var text = place.run.textContent;
    var from = place.offset;
    var to = place.offset;
    if (
      from <= 0 ||
      to >= text.length ||
      /\s/.test(text[from - 1]) ||
      /\s/.test(text[to])
    ) {
      return null;
    }
    while (from > 0 && !/\s/.test(text[from - 1])) {
      --from;
    }
    while (to < text.length && !/\s/.test(text[to])) {
      ++to;
    }
    return {
      start: { run: place.run, offset: from, paragraph: place.paragraph },
      end: { run: place.run, offset: to, paragraph: place.paragraph },
    };
  }

  /// States @p style on what @p at covers, cutting a run covered in part so
  /// the mark lands on the covered text alone. Answers the range marked, or
  /// null where it cannot be named.
  function markRange(at, style) {
    var start = runFrom(at.start, 1);
    var end = runFrom(at.end, -1);
    if (start === null || end === null) {
      return null;
    }
    if (start.run !== end.run && !coversOnlyText(start, end)) {
      return null;
    }
    if (
      start.paragraph !== end.paragraph &&
      paragraphsBetween(start.paragraph, end.paragraph) === null
    ) {
      return null;
    }

    // an end that covers none of its run steps over to the next one
    var all = runsBetween(start.run, end.run);
    var from = 0;
    var to = all.length - 1;
    if (to < 0) {
      return null;
    }
    var first = start.run;
    var last = end.run;
    var startOffset = start.offset;
    var endOffset = end.offset;
    if (startOffset >= first.textContent.length && from < to) {
      first = all[++from];
      startOffset = 0;
    }
    if (endOffset === 0 && to > from) {
      last = all[--to];
      endOffset = last.textContent.length;
    }
    if (from > to || (first === last && startOffset >= endOffset)) {
      return null;
    }

    if (startOffset > 0) {
      var whole = first.textContent;
      perform(setRunText(first, whole.slice(0, startOffset)));
      var head = first;
      first = perform(insertRun(head, "after", whole.slice(startOffset))).run;
      if (last === head) {
        last = first;
        endOffset -= startOffset;
      }
    }
    if (endOffset < last.textContent.length) {
      var text = last.textContent;
      perform(setRunText(last, text.slice(0, endOffset)));
      perform(insertRun(last, "after", text.slice(endOffset)));
    }

    var runs = runsBetween(first, last);
    for (var i = 0; i < runs.length; ++i) {
      perform(setRunStyle(runs[i], style));
    }
    return {
      start:
        at.start.run === null
          ? at.start
          : { run: first, offset: 0, paragraph: paragraphOf(first) },
      end:
        at.end.run === null
          ? at.end
          : {
              run: last,
              offset: last.textContent.length,
              paragraph: paragraphOf(last),
            },
    };
  }

  /// @p place, or where it is a paragraph without a run the edge of the next
  /// run on the @p direction side; null where neither names text.
  function runFrom(place, direction) {
    if (place.run !== null) {
      return place;
    }
    if (runsOf(place.paragraph).length > 0) {
      return null;
    }
    var side =
      direction > 0
        ? Node.DOCUMENT_POSITION_FOLLOWING
        : Node.DOCUMENT_POSITION_PRECEDING;
    var beyond = allRuns().filter(function (run) {
      return (place.paragraph.compareDocumentPosition(run) & side) !== 0;
    });
    var run = direction > 0 ? beyond[0] : beyond.pop();
    return run === undefined
      ? null
      : {
          run: run,
          offset: direction > 0 ? 0 : run.textContent.length,
          paragraph: paragraphOf(run),
        };
  }

  /// The runs @p at reaches, for what a toggle or a host's buttons read.
  function coveredRuns(at) {
    if (at === null || isCollapsed(at)) {
      return at === null || at.start.run === null ? [] : [at.start.run];
    }
    var start = runFrom(at.start, 1);
    var end = runFrom(at.end, -1);
    return start === null || end === null
      ? []
      : runsBetween(start.run, end.run);
  }

  // A mark a toggle set on a collapsed caret, waiting for the next typed
  // text; dropped when the caret moves away from where it was set.
  shared.pending = null;
  var pendingAt = null;

  function dropPending() {
    shared.pending = null;
    pendingAt = null;
  }

  /// Whether @p at is a collapsed caret still where a pending mark was set.
  function pendingApplies(at) {
    return (
      shared.pending !== null &&
      at !== null &&
      isCollapsed(at) &&
      samePlace(pendingAt, at.start)
    );
  }

  /// The paragraphs a `format` of @p style's `list` or `level` changes: on a
  /// collapsed caret in a list a list type switches the whole list. Null
  /// where the core would refuse one of them; only the first needs checking,
  /// as each after it follows the one before.
  function listTargets(paragraphs, style, at) {
    var first = listOf(paragraphs[0]);
    if (typeof style.list === "string" && isCollapsed(at) && first !== null) {
      return paragraphsOfList(paragraphs[0]);
    }
    if (
      style.list === undefined &&
      !paragraphs.every(function (each) {
        return listOf(each) !== null;
      })
    ) {
      return null;
    }
    if (style.level !== undefined && style.list !== null) {
      var want = {
        type: style.list || first.type,
        level: style.level,
      };
      var definition = definitionFor(paragraphs[0], want);
      if (
        definition === null ||
        definition.levels[style.level] === undefined ||
        (style.level > 0 &&
          deepestFor(paragraphs[0], definition.style) < style.level)
      ) {
        return null;
      }
    }
    return paragraphs;
  }

  /// The list @p paragraph takes from @p style, a `format` of `list` or
  /// `level`; undefined where it stays as it is. Without a level a paragraph
  /// keeps its own, as deep as the item before it lets it go.
  function listFor(paragraph, style) {
    var current = listOf(paragraph);
    if (style.list === null) {
      return current === null ? undefined : null;
    }
    var type = style.list || current.type;
    var level = style.level;
    if (level === undefined) {
      level = current === null ? 0 : current.level;
      var definition = definitionFor(paragraph, { type: type, level: level });
      level = Math.min(level, deepestFor(paragraph, definition.style));
    }
    if (current !== null && current.type === type && current.level === level) {
      return undefined;
    }
    return { type: type, level: level };
  }

  /// Puts the selection back on @p at after its paragraphs moved.
  function reselect(at) {
    if (at.start.run === null || at.end.run === null) {
      shared.restore(at.start);
      return;
    }
    var range = document.createRange();
    range.setStart.apply(range, pointIn(at.start));
    range.setEnd.apply(range, pointIn(at.end));
    selectSource(range);
  }

  /// Moves the listed paragraphs @p paragraphs a level deeper, or higher
  /// where @p delta is -1, out of their list from the top level: Tab and
  /// Shift+Tab.
  function shiftLevels(paragraphs, delta, at) {
    shared.gesture += 1;
    var first = listOf(paragraphs[0]);
    if (
      delta > 0 &&
      deepestFor(paragraphs[0], styleNameOf(topListOf(paragraphs[0]))) <
        first.level + 1
    ) {
      refuse(null, "range", at);
      return false;
    }
    paragraphs.forEach(function (paragraph) {
      var current = listOf(paragraph);
      if (current === null) {
        return;
      }
      var level = current.level + delta;
      var list = null;
      if (level >= 0) {
        // the list keeps its style, whatever kind that marks the level with
        var definition = definitionOf(topListOf(paragraph));
        var shown = definition === null ? undefined : definition.levels[level];
        list = {
          type:
            shown === undefined
              ? current.type
              : isOrdered(shown.format)
              ? "ordered"
              : "unordered",
          level: level,
        };
        if (current.style !== undefined) {
          list.style = current.style;
        }
      }
      perform(setParagraphList(paragraph, list));
    });
    reselect(at);
    return true;
  }

  /// States @p style on @p at, for a host's `format` and for a chord. A
  /// collapsed caret marks the word it sits in; at a word boundary, or in a
  /// paragraph holding no run, the mark waits for the next typed text.
  /// Scope `paragraph` holds the range, not the style: a mark inside one
  /// paragraph opens none.
  function format(style, at) {
    shared.gesture += 1;
    if (!odr.editing.isEnabled()) {
      refuse(null, "readOnly", at);
      return false;
    }
    if (!knownStyle(style)) {
      refuse(null, "unsupportedEdit", at);
      return false;
    }
    if (at === null) {
      refuse(null, "range", at);
      return false;
    }
    if (outOfScope(at)) {
      refuse(null, "outOfScope", at);
      return false;
    }
    // every paragraph has to be nameable before any run is marked, or a
    // refusal would leave half a gesture on the page
    var paragraphs = [];
    var listed = style.list !== undefined || style.level !== undefined;
    var restarting = style.listStart !== undefined;
    var relabelling = style.listLabel !== undefined;
    var indents = style.indent !== undefined;
    if (
      style.align !== undefined ||
      indents ||
      listed ||
      restarting ||
      relabelling
    ) {
      paragraphs = paragraphsAt(at);
      // a list's level indents its items
      if (
        paragraphs === null ||
        (indents && (listed || paragraphs.some(listOf)))
      ) {
        refuse(null, "range", at);
        return false;
      }
    }
    var targets = listed ? listTargets(paragraphs, style, at) : [];
    // a restart along with a list change is checked where the change itself
    // decides it: a bulleted or nested target, or none
    if (
      targets === null ||
      (restarting &&
        !listed &&
        setListStart(paragraphs[0], style.listStart) === null) ||
      (restarting &&
        listed &&
        (style.list === null ||
          style.list === "unordered" ||
          (style.level !== undefined && style.level !== 0))) ||
      (relabelling &&
        !listed &&
        !paragraphs.every(function (paragraph) {
          return setListLabel(paragraph, style.listLabel) !== null;
        })) ||
      (relabelling &&
        listed &&
        !paragraphs.every(function (paragraph) {
          return kindAfter(paragraph, style) === kindOfLabel(style.listLabel);
        }))
    ) {
      refuse(null, "range", at);
      return false;
    }
    var align = function () {
      var own = {};
      if (style.align !== undefined) {
        own.align = style.align;
      }
      if (indents) {
        own.indent = style.indent;
      }
      if (Object.keys(own).length > 0) {
        paragraphs.forEach(function (paragraph) {
          perform(setParagraphStyle(paragraph, own));
        });
      }
      targets.forEach(function (target) {
        var list = listFor(target, style);
        if (list !== undefined) {
          if (list === null) {
            perform(setParagraphList(target, null));
          } else {
            enterList(target, list);
          }
        }
      });
      // where it restarts follows from the list the paragraph is now in
      if (restarting) {
        perform(setListStart(paragraphs[0], style.listStart));
      }
      // one step per level of a list style, which every list of it shows
      for (var j = 0; j < paragraphs.length && relabelling; ++j) {
        var shown = listLabelOf(paragraphs[j]);
        if (JSON.stringify(shown) !== JSON.stringify(style.listLabel)) {
          perform(setListLabel(paragraphs[j], style.listLabel));
        }
      }
    };

    var text = textKeysOf(style);
    var caretInWord = null;
    if (text === null) {
      align();
      if (listed || restarting || relabelling) {
        reselect(at);
      }
      reportSelection(true);
      return true;
    }
    if (isCollapsed(at)) {
      var word = wordAround(at);
      if (word === null) {
        align();
        if (listed || restarting || relabelling) {
          reselect(at);
        }
        shared.pending = pendingApplies(at)
          ? merged(shared.pending, text)
          : text;
        pendingAt = at.start;
        reportSelection(true);
        return true;
      }
      caretInWord = at.start.offset - word.start.offset;
      at = word;
    }
    var marked = markRange(at, text);
    if (marked === null) {
      refuse(null, "range", at);
      return false;
    }
    align();
    if (caretInWord === null) {
      selectRange(marked);
    } else {
      placeCaret(marked.start.run, caretInWord);
      reportSelection(true);
    }
    return true;
  }

  /// The style a toggle reads at @p at: the caret's word or the selection,
  /// with a pending mark over it.
  function shownAt(at) {
    if (at === null) {
      return {};
    }
    var covering = isCollapsed(at) ? wordAround(at) || at : at;
    var summary = summaryOf(coveredRuns(covering));
    var paragraphs = paragraphsAt(at);
    if (paragraphs !== null) {
      var align = alignOf(paragraphs[0]);
      for (var i = 1; i < paragraphs.length && align !== null; ++i) {
        if (alignOf(paragraphs[i]) !== align) {
          align = null;
        }
      }
      if (align !== null) {
        summary.align = align;
      }
      var lists = paragraphs.map(listOf);
      var indents = paragraphs.map(indentOf).map(centimetres);
      if (
        !lists.some(Boolean) &&
        indents.every(function (indent) {
          return indent === indents[0];
        })
      ) {
        summary.indent = indents[0];
      }
      var same = function (key) {
        return lists.every(function (list) {
          return (list && list[key]) === (lists[0] && lists[0][key]);
        });
      };
      if (same("type")) {
        summary.list = lists[0] === null ? null : lists[0].type;
        if (lists[0] !== null && same("level")) {
          summary.level = lists[0].level;
        }
      }
      if (
        lists[0] !== null &&
        lists[0].type === "ordered" &&
        lists[0].level === 0
      ) {
        summary.listStart = listStartOf(paragraphs[0]);
      }
      var labels = paragraphs.map(function (paragraph) {
        return JSON.stringify(listLabelOf(paragraph));
      });
      if (
        lists[0] !== null &&
        labels.every(function (label) {
          return label === labels[0];
        })
      ) {
        summary.listLabel = listLabelOf(paragraphs[0]);
      }
    }
    return pendingApplies(at) ? merged(summary, shared.pending) : summary;
  }

  // half an inch, as Word's buttons
  var INDENT_STEP = 48;
  // 22in, the most Word takes
  var MAX_INDENT = 2112;

  /// Moves the paragraphs the selection reaches a step in, or out where
  /// @p out: a list by a level, any other by `INDENT_STEP`.
  function shiftIndent(out) {
    shared.finishComposition();
    return withView(function () {
      shared.recordWritten();
      var at = rangeOf({});
      if (!odr.editing.isEnabled()) {
        refuse(null, "readOnly", at);
        return false;
      }
      var paragraphs = at === null ? null : paragraphsAt(at);
      if (paragraphs === null) {
        refuse(null, "range", at);
        return false;
      }
      if (outOfScope(at)) {
        refuse(null, "outOfScope", at);
        return false;
      }
      var listed = listOf(paragraphs[0]) !== null;
      if (!offers("data-odr-formats", listed ? "level" : "indent")) {
        refuse(null, "unsupportedEdit", at);
        return false;
      }
      if (listed) {
        var shifted = shiftLevels(paragraphs, out ? -1 : 1, at);
        reportSelection(shifted);
        return shifted;
      }
      shared.gesture += 1;
      paragraphs.forEach(function (paragraph) {
        var indent = indentOf(paragraph);
        var next = out
          ? Math.max(indent - INDENT_STEP, 0)
          : Math.min(indent + INDENT_STEP, MAX_INDENT);
        // one past the bound already stays
        var moves = out ? next < indent : next > indent;
        if (moves && listOf(paragraph) === null) {
          perform(setParagraphStyle(paragraph, { indent: centimetres(next) }));
        }
      });
      reportSelection(true);
      return true;
    });
  }

  /// Flips @p property at @p at; a mixed selection turns on, as Word does.
  function toggle(property, at) {
    var style = {};
    if (listTypes[property] !== undefined) {
      var type = listTypes[property];
      style.list = shownAt(at).list === type ? null : type;
    } else if (positions[property] !== undefined) {
      var raised = shownAt(at).position === positions[property];
      style.position = raised ? "normal" : positions[property];
    } else if (toggles.indexOf(property) !== -1) {
      style[property] = shownAt(at)[property] !== true;
    } else {
      refuse(null, "unsupportedEdit", at);
      return false;
    }
    return format(style, at);
  }

  /// Marks @p typed, which `replaceRange` just put before @p caret, with the
  /// pending mark, and answers where the caret then sits.
  function applyPending(caret, typed) {
    var mark = shared.pending;
    dropPending();
    var marked = markRange(
      {
        start: {
          run: caret.run,
          offset: caret.offset - typed.length,
          paragraph: caret.paragraph,
        },
        end: caret,
      },
      mark
    );
    if (marked === null) {
      return caret;
    }
    return {
      run: marked.end.run,
      offset: marked.end.run.textContent.length,
      paragraph: marked.end.paragraph,
    };
  }

  // what the selection last reported, so a move that changes nothing is quiet
  var lastReported = null;

  /// Reports what the selection shows; @p force says so even where it did
  /// not change, as when a pending mark was set over it.
  function reportSelection(force) {
    if (!odr.editing.isEnabled()) {
      return;
    }
    var at = rangeOf({});
    if (shared.pending !== null && !pendingApplies(at)) {
      dropPending();
    }
    var summary = shownAt(at);
    var key = JSON.stringify(summary);
    if (key === lastReported && force !== true) {
      return;
    }
    lastReported = key;
    odr.editing.selectionChanged(summary);
  }

  document.addEventListener("selectionchange", function () {
    reportSelection(false);
    markActiveFrame();
    markSelectedFrame();
  });

  // ------------------------------------------------------------ frame boxes

  // the handles on the frame the selection holds whole, null for none
  shared.handles = null;

  /// Whether @p frame takes a place as well as a size: one the page places
  /// itself, as on a slide, not one in the flow of the text, nor one an odf
  /// transform places, which turns it about its corner.
  function isPlaced(frame) {
    return (
      frame.style.position === "absolute" &&
      !/^0(px)? 0(px)?/.test(frame.style.transformOrigin)
    );
  }

  /// The element of the model @p element shows; null for none, as in the
  /// header of a page.
  function modelOf(element) {
    var view = viewAdapter();
    if (!view) {
      return element;
    }
    var shown = element.closest("[data-odr-source-id]");
    var record = shown === null ? undefined : view.mapping(shown);
    return record === undefined ? null : record.source;
  }

  /// Draws handles on the frame the selection holds whole, and takes them
  /// off any other.
  function markSelectedFrame() {
    var whole = odr.editing.isEnabled() ? selectedWhole() : null;
    var frame =
      whole !== null && whole.tagName !== "BR" && whole.tagName !== "TABLE"
        ? shownOf(whole)
        : null;
    if (shared.handles !== null && shared.handles.parentNode === frame) {
      return;
    }
    if (shared.handles !== null) {
      shared.handles.parentNode.removeChild(shared.handles);
      shared.handles = null;
    }
    if (frame === null) {
      return;
    }
    shared.handles = document.createElement("div");
    shared.handles.className = "odr-frame-handles";
    shared.handles.setAttribute("contenteditable", "false");
    var kinds = isPlaced(frame)
      ? ["move", "nw", "n", "ne", "e", "se", "s", "sw", "w"]
      : ["se"];
    kinds.forEach(function (kind) {
      var handle = document.createElement("div");
      handle.className = "odr-frame-handle";
      handle.setAttribute("data-odr-handle", kind);
      shared.handles.appendChild(handle);
    });
    frame.appendChild(shared.handles);
  }

  // A handle resizes the frame from its edge, the move layer of a placed
  // frame moves it; the frame follows the pointer and the box is one edit,
  // on release. A press on the move layer that does not move puts the caret
  // where it was.
  root.addEventListener("pointerdown", function (event) {
    var kind =
      shared.handles !== null && event.button === 0
        ? event.target.getAttribute("data-odr-handle")
        : null;
    if (kind === null || !shared.handles.contains(event.target)) {
      return;
    }
    event.preventDefault();
    var frame = shared.handles.parentNode;
    // the box as the renderer wrote it, which layout rounds to pixels
    var start = {
      x: event.clientX,
      y: event.clientY,
      left: pixels(frame.style.left, frame.offsetLeft),
      top: pixels(frame.style.top, frame.offsetTop),
      width: pixels(frame.style.width, frame.offsetWidth),
      height: pixels(frame.style.height, frame.offsetHeight),
    };
    var zoom = frame.getBoundingClientRect().width / start.width || 1;
    var before = {};
    Object.keys(boxProperties).forEach(function (key) {
      before[key] = frame.style[boxProperties[key]];
    });
    var box = null;
    var target = event.target;
    try {
      target.setPointerCapture(event.pointerId);
    } catch (error) {
      // a pointer the browser did not report, as a script dispatches one
    }

    var follow = function (moved) {
      var dx = (moved.clientX - start.x) / zoom;
      var dy = (moved.clientY - start.y) / zoom;
      var left = start.left;
      var top = start.top;
      var width = start.width;
      var height = start.height;
      if (kind === "move") {
        left += dx;
        top += dy;
      } else {
        // a frame keeps at least a handle's breadth
        if (/e/.test(kind)) {
          width = Math.max(8, start.width + dx);
        }
        if (/w/.test(kind)) {
          width = Math.max(8, start.width - dx);
          left = start.left + start.width - width;
        }
        if (/s/.test(kind)) {
          height = Math.max(8, start.height + dy);
        }
        if (/n/.test(kind)) {
          height = Math.max(8, start.height - dy);
          top = start.top + start.height - height;
        }
      }
      box = {};
      if (left !== start.left || top !== start.top) {
        box.x = centimetres(left);
        box.y = centimetres(top);
      }
      if (width !== start.width || height !== start.height) {
        box.width = centimetres(width);
        box.height = centimetres(height);
      }
      Object.keys(boxProperties).forEach(function (key) {
        frame.style[boxProperties[key]] =
          box[key] === undefined ? before[key] : box[key];
      });
    };
    var release = function (ended) {
      target.removeEventListener("pointermove", follow);
      target.removeEventListener("pointerup", release);
      target.removeEventListener("pointercancel", release);
      Object.keys(boxProperties).forEach(function (key) {
        frame.style[boxProperties[key]] = before[key];
      });
      var moved = box !== null && Object.keys(box).length > 0;
      if (ended.type === "pointerup" && moved) {
        shared.gesture += 1;
        if (odr.editing.scope() === "paragraph") {
          refuse(null, "outOfScope", null);
          return;
        }
        withView(function () {
          perform(setFrameBox(modelOf(frame), box));
        });
        return;
      }
      if (ended.type === "pointerup" && kind === "move") {
        shared.handles.parentNode.removeChild(shared.handles);
        shared.handles = null;
        var at = document.caretRangeFromPoint
          ? document.caretRangeFromPoint(ended.clientX, ended.clientY)
          : null;
        if (at !== null) {
          window.getSelection().removeAllRanges();
          window.getSelection().addRange(at);
        }
      }
    };
    target.addEventListener("pointermove", follow);
    target.addEventListener("pointerup", release);
    target.addEventListener("pointercancel", release);
  });

  // Escape in a text box on a slide selects the box, so Delete takes it
  document.addEventListener("keydown", function (event) {
    if (
      event.key !== "Escape" ||
      !odr.editing.isEnabled() ||
      !odr.takesKeys("shortcuts")
    ) {
      return;
    }
    var frame = selectedIn("[data-odr-page] .odr-text-frame[data-odr-id]");
    if (frame !== null) {
      event.preventDefault();
      selectWhole(frame);
    }
  });

  // a press on a picture selects it whole, which a browser does not do
  root.addEventListener("mousedown", function (event) {
    if (!odr.editing.isEnabled() || event.button !== 0) {
      return;
    }
    var pressed = modelOf(event.target);
    var picture = pressed === null ? null : pictureOf(pressed, root);
    // a comment, a table and a shape have text of their own, where a press
    // puts the caret; a shape is selected beside it
    if (
      picture !== null &&
      !/^(X-ANNOTATION|TABLE)$/.test(picture.tagName) &&
      !picture.contains(pressed.closest("x-p"))
    ) {
      event.preventDefault();
      selectWhole(picture);
    }
  });

  /// Puts the caret into the cell after @p cell, or before it with @p back;
  /// past the last cell a row is added, as Word does.
  function moveToCell(cell, back) {
    var table = cell.closest("table");
    var cells = [];
    for (var r = 0; r < table.rows.length; ++r) {
      cells.push.apply(cells, table.rows[r].cells);
    }
    var by = back ? -1 : 1;
    var at = cells.indexOf(cell) + by;
    // a cell may hold no paragraph a caret goes into
    while (cells[at] !== undefined && cells[at].querySelector("x-p") === null) {
      at += by;
    }
    var next = cells[at];
    if (next === undefined) {
      if (!back) {
        shared.tableGesture(true, true, { after: true });
      }
      return;
    }
    shared.finishComposition();
    withView(function () {
      shared.restore({
        paragraph: next.querySelector("x-p"),
        run: null,
        offset: 0,
      });
      return true;
    });
  }

  // Tab and Shift+Tab move list items a level, and else from cell to cell;
  // outside both Tab types a tab, as it does in Word
  document.addEventListener("keydown", function (event) {
    if (
      event.key !== "Tab" ||
      event.ctrlKey ||
      event.metaKey ||
      event.altKey ||
      !odr.editing.isEnabled() ||
      !odr.takesKeys("shortcuts")
    ) {
      return;
    }
    var at = rangeOf({});
    var paragraphs = at === null ? null : paragraphsAt(at);
    // a control the host put on the page keeps its Tab
    var target = event.target;
    if (
      paragraphs === null ||
      (target instanceof Element &&
        target !== document.body &&
        !target.isContentEditable)
    ) {
      return;
    }
    var list = listOf(paragraphs[0]);
    var cell = paragraphs[0].closest("td");
    event.preventDefault();
    if (list === null && cell !== null) {
      moveToCell(cell, event.shiftKey);
      return;
    }
    if (list === null && event.shiftKey) {
      return;
    }
    if (outOfScope(at)) {
      refuse(null, "outOfScope", at);
      return;
    }
    shared.finishComposition();
    withView(function () {
      shared.recordWritten();
      if (list !== null) {
        return shiftLevels(paragraphs, event.shiftKey ? -1 : 1, at);
      }
      shared.gesture += 1;
      var caret = shared.typeOver(at, "\t", at);
      if (caret === null) {
        refuse(null, "range", at);
        return;
      }
      shared.restore(caret);
    });
  });

  // ----------------------------------------------------------------- frames

  // On a slide or a drawing page the frame the caret is in, and every empty
  // one, are marked for `document.css`. A text document's frames are left
  // alone: its pages may be a projection that watches the source's attributes.

  var activeFrame = null;
  var activePage = null;

  function markActiveFrame() {
    var page = odr.editing.isEnabled() ? selectedPage() : null;
    // a slide or a text box just inserted is entered before it was marked
    if (page !== activePage) {
      markFrames(page);
      activePage = page;
    }
    var node = page === null ? null : window.getSelection().anchorNode;
    var element = node && (node.nodeType === 1 ? node : node.parentElement);
    var frame = element ? element.closest(".odr-text-frame") : null;
    if (frame === activeFrame) {
      return;
    }
    if (activeFrame !== null) {
      activeFrame.classList.remove("odr-text-frame-active");
    }
    if (frame !== null) {
      frame.classList.add("odr-text-frame-active");
    }
    activeFrame = frame;
  }

  // a lazy slide fills after the mode was turned on
  document.addEventListener("odr-chunk-filled", function (event) {
    if (odr.editing.isEnabled()) {
      markFrames(event.target);
    }
  });

  /// Marks the empty frames of @p page, or of every page where it is
  /// undefined; a null page is none.
  function markFrames(page) {
    var scopes = page === undefined ? pages() : page === null ? [] : [page];
    scopes.forEach(function (scope) {
      scope.querySelectorAll(".odr-text-frame").forEach(function (frame) {
        var empty = Array.prototype.every.call(
          frame.querySelectorAll("x-p"),
          function (paragraph) {
            return paragraph.textContent === "";
          }
        );
        frame.classList.toggle("odr-text-frame-empty", empty);
      });
    });
  }

  Object.assign(shared, {
    properties: properties,
    toggling: toggling,
    aligning: aligning,
    paragraphKeys: paragraphKeys,
    paragraphsAt: paragraphsAt,
    markRange: markRange,
    dropPending: dropPending,
    pendingApplies: pendingApplies,
    listTargets: listTargets,
    shiftLevels: shiftLevels,
    format: format,
    shiftIndent: shiftIndent,
    toggle: toggle,
    applyPending: applyPending,
    reportSelection: reportSelection,
    modelOf: modelOf,
    markSelectedFrame: markSelectedFrame,
    markActiveFrame: markActiveFrame,
    markFrames: markFrames,
  });
})();
