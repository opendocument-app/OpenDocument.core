// The text editor. `document-*.js` are its parts, in the order the page loads
// them, and `document.js` attaches it to `odr.editing`. It owns the edit: it
// cancels what the browser was about to do and splices the source itself, so
// the markup stays what the renderer wrote. See
// `docs/design/document-editing.md`.
//
// This part is the document in the page: its runs, paragraphs and pages, and
// the ids that name them.
(function () {
  "use strict";

  var odr = (window.odr = window.odr || {});

  // A view with no addressed page, paragraph or run is not this editor's: a
  // sheet's editing is an overlay, and its cells state no id. A new document
  // has one empty paragraph and no run, and a new drawing only its page.
  if (
    document.querySelector(
      ".odr-pages > [data-odr-page], x-p[data-odr-id], x-s[data-odr-id], " +
        "template.odr-text-box-template"
    ) === null
  ) {
    return;
  }

  /// What the parts share: each hands the later ones its functions, and what
  /// more than one writes is kept here.
  var shared = (odr.documentEditor = {});

  var listeners = [];

  /// Listens once every part is loaded: a page that links them can be used
  /// while they still arrive.
  function listen(target, type, listener) {
    listeners.push([target, type, listener]);
  }

  function startListening() {
    listeners.splice(0).forEach(function (entry) {
      entry[0].addEventListener(entry[1], entry[2]);
    });
  }

  var root = document.body;

  /// What holds the document's elements: the page, or the source a view
  /// projects.
  function modelRoot() {
    return viewAdapter() ? odr.documentView.source : root;
  }

  function viewAdapter() {
    return odr.documentView && odr.documentView.active()
      ? odr.documentView
      : null;
  }

  function withView(action) {
    var view = viewAdapter();
    view = view || plainView;
    var before = view.capture(),
      first = shared.done.length;
    ++held;
    view.begin();
    try {
      return action();
    } finally {
      var after = view.capture();
      for (var i = first; i < shared.done.length; ++i) {
        if (!shared.done[i].selectionBefore) {
          shared.done[i].selectionBefore = before;
          shared.done[i].selectionAfter = after;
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
  var held = 0;
  var unheard = false;

  function logChanged() {
    unheard = held > 0;
    if (!unheard) {
      odr.editing.changed();
      shared.markFrames(selectedPage());
    }
  }

  // the selection in the document's own elements, where no view projects them
  var plainView = {
    begin: function () {},
    end: function () {},
    capture: function () {
      var at = window.getSelection();
      if (at === null || at.anchorNode === null) return null;
      var anchor = shared.placeOf(at.anchorNode, at.anchorOffset, "start");
      var focus = shared.placeOf(at.focusNode, at.focusOffset, "end");
      return anchor && focus ? { anchor: anchor, focus: focus } : null;
    },
    restore: function (at) {
      if (!at) return;
      var point = function (place) {
        return place.run === null
          ? [place.paragraph, 0]
          : shared.pointIn(place);
      };
      var a = point(at.anchor);
      var f = point(at.focus);
      window.getSelection().setBaseAndExtent(a[0], a[1], f[0], f[1]);
    },
  };

  function selectSource(range) {
    var view = viewAdapter();
    if (view) {
      view.select(range);
      return;
    }
    var selection = window.getSelection();
    selection.removeAllRanges();
    selection.addRange(range);
  }

  // ---------------------------------------------------------------- address

  // ids for the elements this page creates, `<client>:<n>`; the render wrote
  // numbers, and replay tells the two apart by the type. A page that is not
  // connected draws its client, as the document remembers every id it created.
  shared.client = Math.floor(Math.random() * 0x7fffffff);
  var lastMinted = 0;

  function mint() {
    return shared.client + ":" + ++lastMinted;
  }

  /// The id @p text spells: a number the render wrote, else a created id.
  function idFrom(text) {
    return /^[0-9]+$/.test(text) ? Number(text) : text;
  }

  function idOf(element) {
    return element === null
      ? null
      : idFrom(element.getAttribute("data-odr-id"));
  }

  function pageIdOf(page) {
    return idFrom(page.getAttribute("data-odr-page"));
  }

  /// The run @p node sits in, or null where it sits outside every run. A
  /// paragraph carries an address too, so the tag is part of the question.
  function runOf(node) {
    if (node === null || node === undefined) {
      return null;
    }
    var element = node.nodeType === 1 ? node : node.parentElement;
    return element === null ? null : element.closest("x-s[data-odr-id]");
  }

  /// What wraps a field: its text has no address, so no edit reaches into it.
  var FIELD = 'x-s[contenteditable="false"]';

  /// What a paragraph shows that no edit names: its list or heading marker.
  var MARKER = "x-s.odr-list-marker,x-s.odr-heading-marker";

  /// A line drawn over the text: it takes no room, and a caret passes it.
  var LINE =
    '.odr-stroke[style*="position:absolute"],' +
    '.odr-stroke[style*="position: absolute"]';

  /// Whether @p node holds nothing that takes room in its paragraph.
  function takesNoRoom(node) {
    return (
      node.nodeType === 1 &&
      (node.matches(LINE) ||
        (node.nodeName === "X-S" &&
          !node.hasAttribute("data-odr-id") &&
          Array.prototype.every.call(node.childNodes, takesNoRoom)))
    );
  }

  /// The field @p node sits in, or null.
  function fieldOf(node) {
    if (node === null || node === undefined) {
      return null;
    }
    var element = node.nodeType === 1 ? node : node.parentElement;
    return element === null ? null : element.closest(FIELD);
  }

  function paragraphOf(node) {
    if (node === null || node === undefined) {
      return null;
    }
    var element = node.nodeType === 1 ? node : node.parentElement;
    return element === null ? null : element.closest("x-p[data-odr-id]");
  }

  /// The runs of @p paragraph, in document order - one under a span or a link
  /// counts as the paragraph's, one of a comment or text box it holds not.
  function runsOf(paragraph) {
    return Array.prototype.filter.call(
      paragraph.querySelectorAll("x-s[data-odr-id]"),
      function (run) {
        return paragraphOf(run) === paragraph;
      }
    );
  }

  // ------------------------------------------------------------------- page

  /// Whether @p node is a line box: a `<br>` or `<wbr>` without an address,
  /// which a line break carries.
  function isLineBox(node) {
    return (
      (node.nodeName === "BR" || node.nodeName === "WBR") &&
      !node.hasAttribute("data-odr-id")
    );
  }

  /// The line box @p paragraph ends with, or null.
  function lineBoxOf(paragraph) {
    var last = paragraph.lastChild;
    return last !== null && isLineBox(last) ? last : null;
  }

  /// The line breaks of @p paragraph, not of a text box it holds.
  function breaksOf(paragraph) {
    return Array.prototype.filter.call(
      paragraph.querySelectorAll("br[data-odr-id]"),
      function (lineBreak) {
        return paragraphOf(lineBreak) === paragraph;
      }
    );
  }

  /// The last line break of @p paragraph where nothing a reader sees follows
  /// it, else null.
  function trailingBreakOf(paragraph) {
    var breaks = breaksOf(paragraph);
    if (breaks.length === 0) {
      return null;
    }
    var last = breaks[breaks.length - 1];
    var tail = document.createRange();
    tail.setStartAfter(last);
    tail.setEnd(paragraph, paragraph.childNodes.length);
    var fragment = tail.cloneContents();
    return fragment.textContent === "" &&
      fragment.querySelector("[data-odr-id],img," + FIELD) === null
      ? last
      : null;
  }

  /// The renderer ends a paragraph with `<br>` where its last line holds
  /// nothing and `<wbr>` where it holds something; keeping to that makes an
  /// edited page look like a freshly rendered one.
  function refreshLineBox(paragraph) {
    var box;
    while ((box = lineBoxOf(paragraph)) !== null) {
      paragraph.removeChild(box);
    }
    // a picture is content the same way text is, as the renderer has it
    var holds =
      paragraph.textContent !== "" ||
      !Array.prototype.every.call(paragraph.children, takesNoRoom);
    var blank = !holds || trailingBreakOf(paragraph) !== null;
    paragraph.appendChild(document.createElement(blank ? "br" : "wbr"));
  }

  /// A copy of @p element carrying what it looks like and none of what it
  /// holds. @p id is null for a wrapper no operation names.
  function shellCopy(element, id) {
    var copy = element.cloneNode(false);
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
  function isListBox(element) {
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
  function paragraphBeside(paragraph, direction, overEmpty) {
    var sibling =
      direction < 0 ? "previousElementSibling" : "nextElementSibling";
    var child = direction < 0 ? "lastElementChild" : "firstElementChild";
    var at = paragraph;
    do {
      while (at[sibling] === null) {
        at = at.parentElement;
        if (!isListBox(at)) {
          return null;
        }
      }
      at = at[sibling];
      while (isListBox(at) && at[child] !== null) {
        at = at[child];
      }
    } while (overEmpty && isListBox(at));
    return at.tagName === "X-P" ? at : null;
  }

  /// The paragraph a merge into @p paragraph takes, as the core finds it.
  function paragraphAfter(paragraph) {
    return paragraphBeside(paragraph, 1, true);
  }

  /// The paragraph whose `paragraphAfter` @p paragraph is.
  function paragraphBefore(paragraph) {
    return paragraphBeside(paragraph, -1, true);
  }

  /// The element @p id names in the model, the page or the source a view
  /// projects; null where there is none.
  function addressed(id) {
    return modelRoot().querySelector('[data-odr-id="' + String(id) + '"]');
  }

  /// Puts @p element back into @p parent before @p at, or ahead of the line
  /// box where @p at went: a merge in the same gesture replaces the box.
  function putBack(parent, element, at) {
    if (at !== null && at.parentNode === parent) {
      parent.insertBefore(element, at);
      return;
    }
    var box = parent.nodeName === "X-P" ? lineBoxOf(parent) : null;
    parent.insertBefore(element, box);
    if (parent.nodeName === "X-P") {
      refreshLineBox(parent);
    }
  }

  /// `#rrggbb` for a computed `rgb(…)`, null for a transparent one.
  function hexOf(computed) {
    var match = /^rgba?\((\d+),\s*(\d+),\s*(\d+)(?:,\s*([\d.]+))?\)$/.exec(
      computed
    );
    if (match === null || (match[4] !== undefined && Number(match[4]) === 0)) {
      return null;
    }
    var hex = "#";
    for (var i = 1; i <= 3; ++i) {
      hex += ("0" + Number(match[i]).toString(16)).slice(-2);
    }
    return hex;
  }

  /// The left margin @p paragraph shows, in pixels.
  function indentOf(paragraph) {
    return pixels(window.getComputedStyle(paragraph).marginLeft, 0);
  }

  /// Whether the file can hold @p name, a `format` key of
  /// `data-odr-formats` or an insert of `data-odr-inserts`; an attribute
  /// that is not there allows all.
  function offers(attribute, name) {
    var listed = document.body.getAttribute(attribute);
    return listed === null || listed.split(" ").indexOf(name) !== -1;
  }

  // CSS pixels per unit of the lengths the renderer writes
  var pixelsPer = {
    px: 1,
    in: 96,
    cm: 96 / 2.54,
    mm: 96 / 25.4,
    q: 96 / 101.6,
    pt: 96 / 72,
    pc: 16,
  };

  /// The CSS @p length in pixels, @p fallback where it is no fixed one.
  function pixels(length, fallback) {
    var match = /^(-?[0-9.]+)([a-z]+)$/.exec(length);
    return match !== null && pixelsPer[match[2]] !== undefined
      ? parseFloat(match[1]) * pixelsPer[match[2]]
      : fallback;
  }

  /// @p px CSS pixels in centimetres, as `setFrameBox` takes them.
  function centimetres(px) {
    return String(Math.round((px * 2540) / 96) / 1000) + "cm";
  }

  /// In scope `paragraph` an edit starts and ends in one paragraph.
  function outOfScope(at) {
    return (
      odr.editing.scope() === "paragraph" &&
      at.start.paragraph !== at.end.paragraph
    );
  }

  function refuse(event, reason, at) {
    if (event !== null && event.cancelable) {
      event.preventDefault();
    }
    // the id keeps two refusals apart, so the same key in one run and then in
    // another is heard twice
    odr.editing.refuse(reason, {
      id: at === null || at.start.run === null ? null : idOf(at.start.run),
    });
  }

  var FIXED_LENGTH = /^-?(\d+(\.\d+)?|\.\d+)(cm|mm|in|pt|pc|px)$/;

  function pages() {
    return Array.prototype.slice.call(
      document.querySelectorAll(".odr-pages > [data-odr-page]")
    );
  }

  /// The page the selection starts in, or null.
  function selectedPage() {
    var selection = window.getSelection();
    if (selection === null || selection.rangeCount === 0) {
      return null;
    }
    var node = selection.getRangeAt(0).startContainer;
    var element = node.nodeType === 1 ? node : node.parentElement;
    return element === null ? null : element.closest("[data-odr-page]");
  }

  Object.assign(shared, {
    listen: listen,
    startListening: startListening,
    root: root,
    modelRoot: modelRoot,
    viewAdapter: viewAdapter,
    withView: withView,
    logChanged: logChanged,
    plainView: plainView,
    selectSource: selectSource,
    mint: mint,
    idOf: idOf,
    pageIdOf: pageIdOf,
    runOf: runOf,
    FIELD: FIELD,
    MARKER: MARKER,
    LINE: LINE,
    takesNoRoom: takesNoRoom,
    fieldOf: fieldOf,
    paragraphOf: paragraphOf,
    runsOf: runsOf,
    isLineBox: isLineBox,
    lineBoxOf: lineBoxOf,
    breaksOf: breaksOf,
    trailingBreakOf: trailingBreakOf,
    refreshLineBox: refreshLineBox,
    shellCopy: shellCopy,
    isListBox: isListBox,
    paragraphAfter: paragraphAfter,
    paragraphBefore: paragraphBefore,
    paragraphBeside: paragraphBeside,
    addressed: addressed,
    putBack: putBack,
    hexOf: hexOf,
    indentOf: indentOf,
    offers: offers,
    pixels: pixels,
    centimetres: centimetres,
    outOfScope: outOfScope,
    refuse: refuse,
    FIXED_LENGTH: FIXED_LENGTH,
    pages: pages,
    selectedPage: selectedPage,
  });
})();
