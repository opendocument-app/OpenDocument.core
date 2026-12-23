// The text editor, attached to `odr.editing`. It owns the edit: it cancels
// what the browser was about to do and splices the source itself, so the
// markup stays what the renderer wrote. See `docs/design/document-editing.md`.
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
      first = done.length;
    ++held;
    view.begin();
    try {
      return action();
    } finally {
      var after = view.capture();
      for (var i = first; i < done.length; ++i) {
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
  var held = 0;
  var unheard = false;

  function logChanged() {
    unheard = held > 0;
    if (!unheard) {
      odr.editing.changed();
      markFrames(selectedPage());
    }
  }

  // the selection in the document's own elements, where no view projects them
  var plainView = {
    begin: function () {},
    end: function () {},
    capture: function () {
      var at = window.getSelection();
      if (at === null || at.anchorNode === null) return null;
      var anchor = placeOf(at.anchorNode, at.anchorOffset, "start");
      var focus = placeOf(at.focusNode, at.focusOffset, "end");
      return anchor && focus ? { anchor: anchor, focus: focus } : null;
    },
    restore: function (at) {
      if (!at) return;
      var point = function (place) {
        return place.run === null ? [place.paragraph, 0] : pointIn(place);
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
  var client = Math.floor(Math.random() * 0x7fffffff);
  var lastMinted = 0;

  function mint() {
    return client + ":" + ++lastMinted;
  }

  /// The id @p text spells: a number the render wrote, else a created id.
  function idFrom(text) {
    return /^[0-9]+$/.test(text) ? Number(text) : text;
  }

  function idOf(element) {
    return element === null ? null : idFrom(element.getAttribute("data-odr-id"));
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

  // ------------------------------------------------------------------ lists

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

  /// The paragraph a merge into @p paragraph takes, as the core finds it: the
  /// next sibling, or past the ends of the lists and items around them.
  function paragraphAfter(paragraph) {
    var at = paragraph;
    while (at.nextElementSibling === null) {
      at = at.parentElement;
      if (!isListBox(at)) {
        return null;
      }
    }
    var next = at.nextElementSibling;
    while (isListBox(next)) {
      next = next.firstElementChild;
    }
    return next !== null && next.tagName === "X-P" ? next : null;
  }

  /// The paragraph whose `paragraphAfter` @p paragraph is.
  function paragraphBefore(paragraph) {
    var at = paragraph;
    while (at.previousElementSibling === null) {
      at = at.parentElement;
      if (!isListBox(at)) {
        return null;
      }
    }
    var previous = at.previousElementSibling;
    while (isListBox(previous)) {
      previous = previous.lastElementChild;
    }
    return previous !== null && previous.tagName === "X-P" ? previous : null;
  }

  /// The item @p paragraph opens, which an edit splits or merges with it;
  /// null where it opens none or the core keeps its marker.
  function itemOf(paragraph) {
    var item = paragraph.parentElement;
    return item !== null &&
      item.classList.contains("odr-list-item") &&
      item.hasAttribute("data-odr-count")
      ? item
      : null;
  }

  var counts = new WeakMap();

  function countOf(item) {
    if (!counts.has(item)) {
      counts.set(item, JSON.parse(item.getAttribute("data-odr-count")));
    }
    return counts.get(item);
  }

  /// `format_list_number` of `common/list_numbering.cpp`.
  function formatNumber(format, number) {
    var letters = function (base) {
      var result = "";
      for (var n = number; n > 0; n = Math.floor((n - 1) / 26)) {
        result = String.fromCharCode(base + ((n - 1) % 26)) + result;
      }
      return result;
    };
    var roman = function () {
      if (number === 0 || number > 3999) {
        return String(number);
      }
      var values = [1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1];
      var symbols = "M CM D CD C XC L XL X IX V IV I".split(" ");
      var result = "";
      for (var i = 0, n = number; i < values.length; ++i) {
        for (; n >= values[i]; n -= values[i]) {
          result += symbols[i];
        }
      }
      return result;
    };
    switch (format) {
      case "decimal":
        return String(number);
      case "decimal_zero":
        return (number < 10 ? "0" : "") + number;
      case "letter_lower":
        return letters(97);
      case "letter_upper":
        return letters(65);
      case "roman_lower":
        return roman().toLowerCase();
      case "roman_upper":
        return roman();
      default:
        return "";
    }
  }

  /// `ListCounter` of `common/list_numbering.cpp`: the counters of one list,
  /// by level.
  function Counter() {
    this.numbers = [];
    this.formats = [];
  }
  Counter.prototype.advance = function (level, definition) {
    var current = this.numbers[level];
    this.numbers[level] = current == null ? definition.start : current + 1;
    this.formats[level] = definition.format;
    this.numbers.length = level + 1;
    if (definition.format === "bullet") {
      return definition.label;
    }
    var label = definition.label;
    var result = "";
    for (var i = 0; i < label.length; ) {
      var placeholder = 0;
      if (i + 1 < label.length) {
        if (label[i] === "%" && label[i + 1] >= "1" && label[i + 1] <= "9") {
          placeholder = Number(label[i + 1]);
        } else if (label[i] === "\u0001") {
          placeholder = label.charCodeAt(i + 1);
        }
      }
      if (placeholder === 0) {
        result += label[i++];
        continue;
      }
      if (placeholder - 1 < this.numbers.length) {
        var number = this.numbers[placeholder - 1];
        result += formatNumber(
          this.formats[placeholder - 1] || "decimal",
          number == null ? 1 : number
        );
      }
      i += 2;
    }
    return result;
  };
  Counter.prototype.start = function (level, definition) {
    if (this.numbers[level] == null) {
      this.numbers[level] = definition.start;
      this.formats[level] = definition.format;
    }
  };

  /// Writes every list marker again, counted as the core counts: an item
  /// that holds a paragraph of its own advances the counter it names.
  function renumber() {
    var counters = {};
    var items = modelRoot().querySelectorAll(
      "div.odr-list-item[data-odr-count]"
    );
    for (var i = 0; i < items.length; ++i) {
      var paragraph = items[i].firstElementChild;
      if (paragraph === null || paragraph.tagName !== "X-P") {
        continue;
      }
      var count = countOf(items[i]);
      var counter = counters[count.counter];
      if (counter === undefined) {
        counter = counters[count.counter] = new Counter();
      }
      if (count.restart) {
        counter.numbers[count.level] = null;
        counter.numbers.length = count.level + 1;
      }
      (count.above || []).forEach(function (level, at) {
        counter.start(at, level);
      });
      var text = counter.advance(count.level, count);
      var marker = paragraph.querySelector(":scope > x-s.odr-list-marker");
      if (marker !== null) {
        marker.textContent = text + "\t";
      }
    }
  }

  /// Puts @p tail, cut from @p paragraph, into an item of its own after the
  /// one @p paragraph opens, with what followed it there; answers how to
  /// take that back.
  function splitItem(paragraph, tail) {
    var item = itemOf(paragraph);
    if (item === null) {
      return null;
    }
    var copy = shellCopy(item, null);
    var count = Object.assign({}, countOf(item));
    delete count.restart;
    copy.setAttribute("data-odr-count", JSON.stringify(count));
    item.parentNode.insertBefore(copy, item.nextSibling);
    var moved = [];
    for (var node = tail; node !== null; ) {
      var next = node.nextSibling;
      moved.push(node);
      copy.appendChild(node);
      node = next;
    }
    var marker = paragraph.querySelector(":scope > x-s.odr-list-marker");
    if (marker !== null) {
      tail.insertBefore(marker.cloneNode(true), tail.firstChild);
    }
    renumber();
    return function () {
      if (marker !== null) {
        tail.removeChild(tail.firstChild);
      }
      moved.forEach(function (node) {
        item.appendChild(node);
      });
      copy.parentNode.removeChild(copy);
      renumber();
    };
  }

  // ----------------------------------------------------------- list changes

  function isList(element) {
    return isListBox(element) && element.classList.contains("odr-list");
  }

  function isItem(element) {
    return isListBox(element) && element.classList.contains("odr-list-item");
  }

  function isOrdered(format) {
    return format !== "bullet" && format !== "none";
  }

  /// The outermost list @p element is in, null where it is in none.
  function topListOf(element) {
    var top = null;
    for (var at = element.parentElement; isListBox(at); at = at.parentElement) {
      if (isList(at)) {
        top = at;
      }
    }
    return top;
  }

  /// How deep the list @p element is in sits, from 0.
  function depthOf(element) {
    var depth = -1;
    for (var at = element.parentElement; isListBox(at); at = at.parentElement) {
      if (isList(at)) {
        depth += 1;
      }
    }
    return depth;
  }

  var definitions = new WeakMap();

  /// The style and levels of the top-level list @p list, as `data-odr-list`
  /// states them; null for anything else.
  function definitionOf(list) {
    if (!isList(list) || !list.hasAttribute("data-odr-list")) {
      return null;
    }
    if (!definitions.has(list)) {
      definitions.set(list, JSON.parse(list.getAttribute("data-odr-list")));
    }
    return definitions.get(list);
  }

  function styleNameOf(list) {
    var definition = definitionOf(list);
    return definition === null ? null : definition.style;
  }

  /// The list @p paragraph is an item of, as `setParagraphList` spells it;
  /// null where it is in none or the core keeps its marker.
  function listOf(paragraph) {
    var item = itemOf(paragraph);
    if (item === null) {
      return null;
    }
    var count = countOf(item);
    var result = {
      type: isOrdered(count.format) ? "ordered" : "unordered",
      level: depthOf(paragraph),
    };
    // a list the page made has a style the core names on its own
    var style = styleNameOf(topListOf(paragraph));
    if (style !== null && style.indexOf(":") === -1) {
      result.style = style;
    }
    return result;
  }

  /// Whether @p paragraph is an item that holds nothing.
  function isBare(paragraph) {
    return (
      paragraph !== null &&
      listOf(paragraph) !== null &&
      paragraph.querySelector("[data-odr-id]:not(x-s):not(.odr-stroke)") === null &&
      runsOf(paragraph).every(function (run) {
        return run.textContent === "";
      })
    );
  }

  // the levels of the list style the core writes where no neighbour has one,
  // as `default_list_style` and `default_numbering` do
  function defaultDefinition(type) {
    var stated = document.body.getAttribute("data-odr-list-defaults");
    var defaults =
      stated === null
        ? {
            numbers: ["decimal", "letter_lower", "roman_lower"],
            bullets: ["•", "◦", "▪"],
          }
        : JSON.parse(stated);
    var levels = [];
    for (var level = 0; level < 9; ++level) {
      levels.push(
        type === "ordered"
          ? {
              format: defaults.numbers[level % defaults.numbers.length],
              label: "\u0001" + String.fromCharCode(level + 1) + ".",
              start: 1,
            }
          : {
              format: "bullet",
              label: defaults.bullets[level % defaults.bullets.length],
              start: 1,
            }
      );
    }
    return { style: "default:" + type, levels: levels };
  }

  /// Whether @p definition marks @p type at @p level.
  function marks(definition, type, level) {
    var at = definition.levels[level];
    return at !== undefined && isOrdered(at.format) === (type === "ordered");
  }

  /// Whether a new item may join a list of @p definition at @p level: one that
  /// shows a marker there and does not number headings.
  function joinable(definition, level) {
    var at = definition.levels[level];
    return (
      at.format !== "none" && at.label !== "" && definition.headings !== true
    );
  }

  /// The definition @p paragraph takes for @p list, as the core picks a
  /// style: the one stated, else its own list's of the kind, else a joinable
  /// neighbour's, else the default.
  function definitionFor(paragraph, list) {
    var candidates = [paragraph, paragraphBefore(paragraph)];
    candidates.push(paragraphAfter(paragraph));
    for (var i = 0; i < candidates.length; ++i) {
      var near = candidates[i];
      var definition =
        near !== null && itemOf(near) !== null
          ? definitionOf(topListOf(near))
          : null;
      if (definition === null) {
        continue;
      }
      if (
        list.style !== undefined
          ? definition.style === list.style
          : marks(definition, list.type, list.level) &&
            (i === 0 || joinable(definition, list.level))
      ) {
        return definition;
      }
    }
    if (list.style === undefined) {
      return defaultDefinition(list.type);
    }
    var named = Array.prototype.find.call(
      modelRoot().querySelectorAll("div.odr-list[data-odr-list]"),
      function (each) {
        return styleNameOf(each) === list.style;
      }
    );
    return named === undefined ? null : definitionOf(named);
  }

  /// The deepest level @p paragraph may take in a list of @p style, as the
  /// core allows: one below the item before it.
  function deepestFor(paragraph, style) {
    var before = paragraphBefore(paragraph);
    if (
      before === null ||
      itemOf(before) === null ||
      styleNameOf(topListOf(before)) !== style
    ) {
      return 0;
    }
    return depthOf(before) + 1;
  }

  // the moves of the list change being made, each with how to take it back
  var listLog = null;
  // the lists the page made, each counting on its own
  var newLists = 0;

  function place(node, parent, before) {
    var from = node.parentNode;
    var at = node.nextSibling;
    parent.insertBefore(node, before);
    listLog.push(function () {
      if (from === null) {
        node.parentNode.removeChild(node);
      } else {
        putBack(from, node, at);
      }
    });
  }

  function drop(node) {
    var from = node.parentNode;
    var at = node.nextSibling;
    from.removeChild(node);
    listLog.push(function () {
      putBack(from, node, at);
    });
  }

  function setCount(item, count) {
    var before = item.getAttribute("data-odr-count");
    item.setAttribute("data-odr-count", JSON.stringify(count));
    counts.delete(item);
    listLog.push(function () {
      item.setAttribute("data-odr-count", before);
      counts.delete(item);
    });
  }

  /// Puts @p fields over the count of @p item; a `restart` of false takes
  /// the restart away.
  function updateCount(item, fields) {
    var count = Object.assign({}, countOf(item), fields);
    if (count.restart === false) {
      delete count.restart;
    }
    setCount(item, count);
  }

  function setDefinition(list, definition) {
    var before = list.getAttribute("data-odr-list");
    list.setAttribute("data-odr-list", JSON.stringify(definition));
    definitions.delete(list);
    listLog.push(function () {
      list.setAttribute("data-odr-list", before);
      definitions.delete(list);
    });
  }

  /// Moves what follows @p after in @p box into a copy of it after it, and
  /// answers the copy.
  function cutAfter(box, after) {
    var copy = shellCopy(box, null);
    place(copy, box.parentNode, box.nextSibling);
    for (var node = after.nextSibling; node !== null; ) {
      var next = node.nextSibling;
      place(node, copy, null);
      node = next;
    }
    return copy;
  }

  /// Takes @p paragraph out of every list around it, as the core does: the
  /// items and lists it leaves are cut around it.
  function leave(paragraph) {
    while (isItem(paragraph.parentElement)) {
      var item = paragraph.parentElement;
      var list = item.parentElement;
      var itemEmptied = item.firstElementChild === paragraph;
      var listEmptied = itemEmptied && list.firstElementChild === item;
      if (paragraph.nextElementSibling !== null) {
        var rest = cutAfter(item, paragraph);
        if (rest.hasAttribute("data-odr-count")) {
          var count = Object.assign({}, countOf(item));
          delete count.restart;
          setCount(rest, count);
        }
      }
      if (item.nextElementSibling !== null) {
        var after = cutAfter(list, item);
        // a restart stays with the numbering
        var next = after.firstElementChild;
        if (itemEmptied && restarts(item) && itemCounted(next)) {
          updateCount(next, { restart: true, start: countOf(item).start });
        }
      }
      place(paragraph, list.parentNode, list.nextSibling);
      if (itemEmptied) {
        drop(item);
      }
      if (listEmptied) {
        drop(list);
      }
    }
    var marker = paragraph.querySelector(":scope > x-s.odr-list-marker");
    if (marker !== null) {
      drop(marker);
    }
  }

  function newBox(className, role) {
    var box = document.createElement("div");
    box.className = className;
    box.setAttribute("role", role);
    return box;
  }

  /// The counter the items of @p top count on.
  function counterOf(top, definition) {
    var item = top.querySelector("div.odr-list-item[data-odr-count]");
    return item !== null ? countOf(item).counter : definition.counter;
  }

  /// Puts @p paragraph, in no list, into an item at @p level of the list of
  /// @p definition before it, else the one after it, else a new one.
  function join(paragraph, definition, level) {
    var previous = paragraph.previousElementSibling;
    var next = paragraph.nextElementSibling;
    var item = newBox("odr-list-item", "listitem");
    var top;
    var restart = null;
    if (
      level === 0 &&
      styleNameOf(previous) !== definition.style &&
      styleNameOf(next) === definition.style
    ) {
      top = next;
      var first = next.firstElementChild;
      if (restarts(first)) {
        restart = countOf(first).start;
        updateCount(first, {
          restart: false,
          start: definition.levels[0].start,
        });
      }
      place(item, next, first);
    } else {
      var list = previous;
      if (styleNameOf(previous) !== definition.style) {
        list = newBox("odr-list", "list");
        // a redo makes the same list again, which the steps after it join
        var own = definition.made;
        if (own === undefined) {
          own = Object.assign({}, definition);
          own.counter = "new:" + ++newLists;
          // a list made afresh has a style of its own, as the core writes it
          if (own.style.indexOf(":") !== -1) {
            own.style = own.counter;
          }
          if (definition.style.indexOf("default:") === 0) {
            definition.made = own;
          }
        }
        list.setAttribute("data-odr-list", JSON.stringify(own));
        if (own.indent !== undefined) {
          list.style.marginLeft = own.indent;
        }
        place(list, paragraph.parentNode, paragraph);
        restart = definition.levels[0].start;
      }
      top = list;
      for (var depth = 0; depth < level; ++depth) {
        var last = list.lastElementChild;
        var sub = last.lastElementChild;
        if (!isList(sub)) {
          sub = newBox("odr-list", "list");
          place(sub, last, null);
        }
        list = sub;
      }
      place(item, list, null);
    }
    var count = Object.assign({}, definition.levels[level]);
    count.counter = counterOf(top, definitionOf(top));
    count.level = level;
    if (level > 0) {
      count.above = definition.levels.slice(0, level);
    }
    if (restart !== null) {
      count.restart = true;
      count.start = restart;
    }
    setCount(item, count);
    place(paragraph, item, null);
    var marker = document.createElement("x-s");
    marker.className = "odr-list-marker";
    place(marker, paragraph, paragraph.firstChild);

    // a list after it that counts on joins, as the core joins one that
    // continues the numbering or, in a docx, has the same `w:numId`
    var following = top.nextElementSibling;
    if (
      styleNameOf(following) === definition.style &&
      counterOf(following, definitionOf(following)) === count.counter
    ) {
      joinLists(top, following);
    }
  }

  /// Moves the items of @p next, the list right after @p list, into it and
  /// takes it away; an item with no paragraph of its own goes into the item
  /// before it.
  function joinLists(list, next) {
    for (var item = next.firstElementChild; item !== null; ) {
      var following = item.nextElementSibling;
      var last = list.lastElementChild;
      var first = item.firstElementChild;
      if (isItem(last) && isList(first)) {
        for (var child = first; child !== null; ) {
          var sibling = child.nextElementSibling;
          var tail = last.lastElementChild;
          if (child === first && isList(tail)) {
            joinLists(tail, child);
          } else {
            place(child, last, null);
          }
          child = sibling;
        }
        drop(item);
      } else {
        place(item, list, null);
      }
      item = following;
    }
    drop(next);
  }

  /// Puts @p paragraph into @p list, `{type, level, style, indent}` as the wire
  /// has it, or out of its list where that is null; null where the core would
  /// refuse. A list made for it is moved in by `indent`.
  function setParagraphList(paragraph, list) {
    var definition = null;
    var wire = null;
    if (list !== null) {
      definition = definitionFor(paragraph, list);
      if (
        definition === null ||
        definition.levels[list.level] === undefined ||
        (list.level > 0 &&
          deepestFor(paragraph, definition.style) < list.level)
      ) {
        return null;
      }
      wire = { type: list.type, level: list.level };
      if (definition.style.indexOf(":") === -1) {
        wire.style = definition.style;
      } else if (list.indent !== undefined) {
        wire.indent = list.indent;
      }
      if (definition.style === "default:" + list.type) {
        definition.indent = list.indent;
      }
    }
    var from = listOf(paragraph);
    if (from !== null && from.style === undefined) {
      var indent = shiftOf(paragraph);
      if (indent !== undefined) {
        from.indent = indent;
      }
    }
    var log = [];
    return {
      ops: [
        {
          op: "setParagraphList",
          id: idOf(paragraph),
          from: from,
          list: wire,
        },
      ],
      apply: function () {
        listLog = [];
        leave(paragraph);
        if (definition !== null) {
          join(paragraph, definition, list.level);
        }
        log = listLog;
        listLog = null;
        renumber();
      },
      revert: function () {
        for (var i = log.length - 1; i >= 0; --i) {
          log[i]();
        }
        renumber();
      },
    };
  }

  /// What the levels of the list of the item @p paragraph are moved in by;
  /// undefined where that is not known.
  function shiftOf(paragraph) {
    var definition = definitionOf(topListOf(paragraph));
    return definition === null ? undefined : definition.indent;
  }

  /// Puts @p paragraph into @p list for a gesture. A new list stands where the
  /// paragraph or the list it was in stood; in a text document the paragraph
  /// loses its own indents, which would win over the level's.
  function enterList(paragraph, list) {
    var enters = !isItem(paragraph.parentElement);
    var loses =
      enters &&
      offers("data-odr-formats", "indent") &&
      paragraph.closest("[data-odr-page]") === null;
    var into = Object.assign({}, list);
    if (!enters) {
      into.indent = shiftOf(paragraph);
    } else if (loses && indentOf(paragraph) !== 0) {
      into.indent = centimetres(indentOf(paragraph));
    }
    var step = setParagraphList(paragraph, into);
    if (loses && step !== null) {
      perform(setParagraphStyle(paragraph, { indent: null, firstLine: null }));
    }
    perform(step);
  }

  /// The paragraphs of the list @p paragraph is in, top to bottom: what a
  /// list button on a collapsed caret switches.
  function paragraphsOfList(paragraph) {
    var top = topListOf(paragraph);
    return Array.prototype.filter.call(
      top.querySelectorAll("x-p[data-odr-id]"),
      function (each) {
        return isItem(each.parentElement) && topListOf(each) === top;
      }
    );
  }

  function itemCounted(element) {
    return isItem(element) && element.hasAttribute("data-odr-count");
  }

  function restarts(element) {
    return itemCounted(element) && countOf(element).restart === true;
  }

  /// The number the item @p paragraph opens starts its numbering at, null
  /// where it counts on, as `setListStart` spells it; undefined where it is
  /// in no list.
  function listStartOf(paragraph) {
    var item = itemOf(paragraph);
    if (item === null) {
      return undefined;
    }
    var count = countOf(item);
    return restarts(item) && isOrdered(count.format) ? count.start : null;
  }

  /// The nearest top-level list before @p top that numbers its first level,
  /// one that counts with it if there is any, null where there is none.
  function numberedBefore(top) {
    var found = null;
    var shared = null;
    var family = definitionOf(top).family;
    var own = Array.prototype.find.call(top.children, itemCounted);
    var counter = own === undefined ? undefined : countOf(own).counter;
    var lists = modelRoot().querySelectorAll("div.odr-list[data-odr-list]");
    for (var i = 0; i < lists.length && lists[i] !== top; ++i) {
      var first = definitionOf(lists[i]).levels[0];
      if (first !== undefined && isOrdered(first.format)) {
        found = lists[i];
        if (
          family !== undefined
            ? definitionOf(found).family === family
            : Array.prototype.some.call(found.children, function (item) {
                return itemCounted(item) && countOf(item).counter === counter;
              })
        ) {
          shared = found;
        }
      }
    }
    return shared || found;
  }

  /// Makes the items from @p item on that count with it, and their lists,
  /// count on after the list @p numbered, in its style.
  function continueAfter(item, numbered) {
    var definition = definitionOf(numbered);
    var last = Array.prototype.filter
      .call(numbered.children, itemCounted)
      .pop();
    var counter = countOf(last).counter;
    var from = countOf(item).counter;
    var items = modelRoot().querySelectorAll(
      "div.odr-list-item[data-odr-count]"
    );
    var after = false;
    for (var i = 0; i < items.length; ++i) {
      after = after || items[i] === item;
      var count = countOf(items[i]);
      if (!after || count.counter !== from) {
        continue;
      }
      var adopted = Object.assign({}, definition.levels[count.level]);
      adopted.counter = counter;
      adopted.level = count.level;
      if (count.level > 0) {
        adopted.above = definition.levels.slice(0, count.level);
      }
      if (items[i] !== item && count.restart) {
        adopted.restart = true;
        adopted.start = count.start;
      }
      setCount(items[i], adopted);
      var top = topListOf(items[i].firstElementChild || items[i]);
      if (top !== null && styleNameOf(top) !== definition.style) {
        setDefinition(top, definition);
      }
    }
  }

  /// How the level of the item @p paragraph opens marks it, as
  /// `setListLabel` spells it; undefined where it is in no list.
  function listLabelOf(paragraph) {
    var item = itemOf(paragraph);
    if (item === null) {
      return undefined;
    }
    var count = countOf(item);
    return count.format === "bullet"
      ? { bullet: count.label }
      : { format: count.format };
  }

  /// @p level marked with @p label.
  function relabelled(level, label) {
    return Object.assign(
      {},
      level,
      label.bullet !== undefined ? { label: label.bullet } : label
    );
  }

  /// Marks the level of the item @p paragraph opens with @p label in every
  /// list of its style, or of its family where the core states one; null
  /// where the core would refuse.
  function setListLabel(paragraph, label) {
    var item = itemOf(paragraph);
    var top = topListOf(paragraph);
    var definition = definitionOf(top);
    var count = item === null ? null : countOf(item);
    if (
      definition === null ||
      count === null ||
      count.format === "none" ||
      (count.format === "bullet") !== (label.bullet !== undefined)
    ) {
      return null;
    }
    var level = count.level;
    var reaches = function (list) {
      var each = definitionOf(list);
      return definition.family !== undefined
        ? each.family === definition.family
        : each.style === definition.style;
    };
    var log = [];
    return {
      ops: [
        {
          op: "setListLabel",
          id: idOf(paragraph),
          from: listLabelOf(paragraph),
          label: label,
        },
      ],
      apply: function () {
        listLog = [];
        // a pptx level may hold both kinds; the label is for its own
        var kind = function (at) {
          return isOrdered(at.format) === (label.bullet === undefined);
        };
        var lists = modelRoot().querySelectorAll(
          "div.odr-list[data-odr-list]"
        );
        Array.prototype.filter.call(lists, reaches).forEach(function (list) {
          var own = Object.assign({}, definitionOf(list));
          if (kind(own.levels[level])) {
            own.levels = own.levels.slice();
            own.levels[level] = relabelled(own.levels[level], label);
            setDefinition(list, own);
          }
          var items = list.querySelectorAll(
            "div.odr-list-item[data-odr-count]"
          );
          items.forEach(function (each) {
            var counted = countOf(each);
            if (counted.level === level) {
              if (kind(counted)) {
                setCount(each, relabelled(counted, label));
              }
            } else if (
              counted.level > level &&
              counted.above !== undefined &&
              kind(counted.above[level])
            ) {
              var above = counted.above.slice();
              above[level] = relabelled(above[level], label);
              updateCount(each, { above: above });
            }
          });
        });
        log = listLog;
        listLog = null;
        renumber();
      },
      revert: function () {
        for (var i = log.length - 1; i >= 0; --i) {
          log[i]();
        }
        renumber();
      },
    };
  }

  /// Starts the numbering at the item @p paragraph opens again at @p start,
  /// or lets it count on where that is null; null where the core would
  /// refuse.
  function setListStart(paragraph, start) {
    var item = itemOf(paragraph);
    if (
      item === null ||
      depthOf(paragraph) !== 0 ||
      !isOrdered(countOf(item).format) ||
      definitionOf(topListOf(paragraph)).restarts === false
    ) {
      return null;
    }
    var log = [];
    var op = {
      op: "setListStart",
      id: idOf(paragraph),
      from: listStartOf(paragraph),
      start: start,
    };
    var top = topListOf(paragraph);
    if (
      start === null &&
      op.from !== null &&
      top.firstElementChild === item &&
      numberedBefore(top) !== null
    ) {
      continuations.add(op);
    }
    return {
      ops: [op],
      apply: function () {
        listLog = [];
        // a redo of the change before may have made it anew
        var item = itemOf(paragraph);
        var top = topListOf(paragraph);
        var levels = definitionOf(top).levels;
        if (start !== null) {
          updateCount(item, { restart: true, start: start });
        } else if (top.firstElementChild !== item) {
          updateCount(item, { restart: false, start: levels[0].start });
        } else {
          var numbered = numberedBefore(top);
          if (numbered !== null) {
            continueAfter(item, numbered);
            if (top.previousElementSibling === numbered) {
              joinLists(numbered, top);
            }
          }
        }
        log = listLog;
        listLog = null;
        renumber();
      },
      revert: function () {
        for (var i = log.length - 1; i >= 0; --i) {
          log[i]();
        }
        renumber();
      },
    };
  }

  // -------------------------------------------------------------------- log

  // a step holds the operations it puts on the wire and the two halves of
  // taking it back; `done` is what a save reads, `undone` what redo replays
  var done = [];
  var undone = [];

  // undo and redo take all steps of one gesture together
  var gesture = 0;

  function perform(step) {
    if (step === null) {
      return null;
    }
    step.apply();
    return record(step);
  }

  /// Puts @p step on the log without applying it: the page shows it already.
  /// A connected page sends its ops at once.
  function record(step) {
    step.gesture = gesture;
    done.push(step);
    undone.length = 0;
    sent.remember(odr.editing.submit(step.ops), step.ops, function () {
      step.revert();
      done.splice(done.lastIndexOf(step), 1);
    });
    logChanged();
    return step;
  }

  /// The ids of what @p step put in, as the session may restore those; none
  /// without a session.
  function madeBy(step) {
    return !odr.editing.isConnected()
      ? []
      : step.ops
          .map(invertOp)
          .filter(function (op) {
            return op !== null && /^remove(Element|Slide)$/.test(op.op);
          })
          .map(function (op) {
            return op.op === "removeSlide" ? op.page : op.id;
          });
  }

  function takeBack(step) {
    var made = madeBy(step).map(function (id) {
      var element =
        addressed(id) ||
        document.querySelector('[data-odr-page="' + id + '"]');
      if (element !== null) {
        leaving(element);
      }
      return { id: id, element: element };
    });
    step.revert();
    made.forEach(function (each) {
      if (each.element !== null && each.element.parentNode === null) {
        removed.set(String(each.id), each.element);
      }
    });
  }

  function applyAgain(step) {
    step.apply();
    madeBy(step).forEach(function (id) {
      removed.delete(String(id));
    });
  }

  // ------------------------------------------------------------- streaming

  var sent = odr.editing.sentLog(invertOp, applyRemote);

  // the run a merge's paragraph ended with, which its inverse splits after
  var merges = new WeakMap();
  // `setListStart`s that make a list continue another, whose style it takes
  // and which it may join; as in the core, no op takes that back
  var continuations = new WeakSet();

  /// The op that takes @p op back, null for one that has none. See
  /// `docs/design/editing.md`.
  function invertOp(op) {
    switch (op.op) {
      case "setText":
        return { op: "setText", id: op.id, from: op.text, text: op.from };
      case "insertText":
        return { op: "deleteText", id: op.id, offset: op.offset, text: op.text };
      case "deleteText":
        return { op: "insertText", id: op.id, offset: op.offset, text: op.text };
      case "insertRun":
      case "insertLineBreak":
      case "insertImage":
      case "insertStroke":
      case "insertAnnotation":
      case "insertTable":
      case "insertParagraph":
      case "insertTextBox":
      case "restoreElement":
        return { op: "removeElement", id: op.id };
      case "removeElement":
        return { op: "restoreElement", id: op.id };
      case "insertSlide":
        return { op: "removeSlide", page: op.id };
      case "removeSlide":
        return { op: "restoreElement", id: op.page };
      case "moveSlide":
        return { op: "moveSlide", page: op.page, from: op.index, index: op.from };
      case "splitParagraph": {
        var merge = { op: "mergeParagraph", paragraph: op.paragraph, next: op.id };
        merges.set(merge, op.after === undefined ? null : op.after);
        return merge;
      }
      case "mergeParagraph": {
        var split = { op: "splitParagraph", paragraph: op.paragraph, id: op.next };
        var after = merges.get(op);
        if (after !== undefined && after !== null) {
          split.after = after;
        }
        return split;
      }
      case "setTextStyle":
      case "setParagraphStyle":
        return { op: op.op, id: op.id, from: op.style, style: op.from };
      case "setParagraphList":
        return { op: op.op, id: op.id, from: op.list, list: op.from };
      case "setListStart":
        if (continuations.has(op)) {
          return null;
        }
        return { op: op.op, id: op.id, from: op.start, start: op.from };
      case "setListLabel":
        return { op: op.op, id: op.id, from: op.label, label: op.from };
      case "setFrameBox":
        return { op: op.op, id: op.id, from: op.box, box: op.from };
      case "insertRows":
        return { op: "deleteRows", id: op.id, row: op.row, count: op.count };
      case "insertColumns":
        return {
          op: "deleteColumns",
          id: op.id,
          column: op.column,
          count: op.count,
        };
      default:
        return null;
    }
  }

  // what the page took away, by id: a restore puts that back, not a copy
  var removed = new Map();

  /// The element @p id names in the model, the page or the source a view
  /// projects; null where there is none.
  function addressed(id) {
    return modelRoot().querySelector('[data-odr-id="' + String(id) + '"]');
  }

  /// The element @p id names in the model, or in what the page took away: the
  /// session may have ordered an edit there first. Throws where there is none.
  function byId(id) {
    var found = addressed(id);
    removed.forEach(function (element) {
      // what a merge left of a paragraph holds nothing the session knows
      if (found === null && element.odrRemovedFrom.moved === undefined) {
        found =
          element.getAttribute("data-odr-id") === String(id)
            ? element
            : element.querySelector('[data-odr-id="' + String(id) + '"]');
      }
    });
    if (found === null) {
      throw new Error("no element " + id);
    }
    return found;
  }

  /// The step that applies another participant's @p op to this page. Throws
  /// if the page lacks an element the op names.
  function remoteStep(op) {
    switch (op.op) {
      case "setText":
        return setRunText(checkedRun(op.id, 0, op.from, op.from), op.text);
      case "insertText":
      case "deleteText": {
        var at = op.offset;
        var run = checkedRun(
          op.id,
          at,
          op.op === "deleteText" ? op.text : "",
          null
        );
        var text = run.textContent;
        return setRunText(
          run,
          op.op === "insertText"
            ? text.slice(0, at) + op.text + text.slice(at)
            : text.slice(0, at) + text.slice(at + op.text.length)
        );
      }
      case "insertRun":
        if (op.parent !== undefined) {
          return appendRun(byId(op.parent), op.text, op.id);
        }
        return op.after !== undefined
          ? insertRun(byId(op.after), "after", op.text, op.id)
          : insertRun(byId(op.before), "before", op.text, op.id);
      case "insertLineBreak":
        if (op.parent !== undefined) {
          return insertLineBreak(byId(op.parent), "parent", op.id);
        }
        return op.after !== undefined
          ? insertLineBreak(byId(op.after), "after", op.id)
          : insertLineBreak(byId(op.before), "before", op.id);
      case "insertTable":
        return insertTableBefore(
          byId(op.before),
          op.rows,
          op.columns,
          op.id,
          op.paragraphs
        );
      case "insertRows":
      case "insertColumns":
      case "deleteRows":
      case "deleteColumns":
        return remoteTableStep(op);
      case "insertStroke":
        return insertStroke(
          op.page === undefined ? byId(op.paragraph) : pageById(op.page),
          op,
          op.id
        );
      case "insertImage":
        if (op.page !== undefined) {
          return placeImage(pageById(op.page), op, op.id);
        }
        if (op.parent !== undefined) {
          return insertImage(byId(op.parent), "parent", op, op.id);
        }
        return op.after !== undefined
          ? insertImage(byId(op.after), "after", op, op.id)
          : insertImage(byId(op.before), "before", op, op.id);
      case "insertAnnotation":
        if (op.parent !== undefined) {
          return insertAnnotation(byId(op.parent), "parent", op, op.id);
        }
        return op.after !== undefined
          ? insertAnnotation(byId(op.after), "after", op, op.id)
          : insertAnnotation(byId(op.before), "before", op, op.id);
      case "removeElement":
        return removeElement(attached(byId(op.id)));
      case "restoreElement":
        return restoreStep(op.id);
      case "insertParagraph":
        return insertParagraph(byId(op.after), op.id);
      case "splitParagraph": {
        var paragraph = byId(op.paragraph);
        var after = op.after === undefined ? null : byId(op.after);
        var back = removed.get(String(op.id));
        return back === undefined
          ? splitParagraph(paragraph, after, op.id)
          : unmergeParagraph(paragraph, after, back);
      }
      case "mergeParagraph": {
        var merged = byId(op.paragraph);
        var next = byId(op.next);
        if (paragraphAfter(merged) !== next) {
          throw new Error("element " + op.next + " does not follow");
        }
        return mergeParagraph(merged);
      }
      case "insertSlide":
        return slideInsertion(op.index, op.layout, op);
      case "removeSlide":
        return slideRemoval(attached(pageById(op.page)));
      case "moveSlide":
        return slideMove(attached(pageById(op.page)), op.index);
      case "insertTextBox":
        return textBoxInsertion(pageById(op.page), op, op);
      case "setTextStyle":
        return setRunStyle(byId(op.id), op.style);
      case "setParagraphStyle":
        return setParagraphStyle(byId(op.id), op.style);
      case "setFrameBox":
        return setFrameBox(byId(op.id), op.box);
      case "setParagraphList": {
        var listing = setParagraphList(byId(op.id), op.list);
        if (listing === null) {
          throw new Error("paragraph " + op.id + " cannot take that list");
        }
        return listing;
      }
      case "setListStart": {
        var restart = setListStart(byId(op.id), op.start);
        if (restart === null) {
          throw new Error("paragraph " + op.id + " cannot restart");
        }
        return restart;
      }
      case "setListLabel": {
        var relabel = setListLabel(byId(op.id), op.label);
        if (relabel === null) {
          throw new Error("paragraph " + op.id + " cannot take that label");
        }
        return relabel;
      }
      default:
        throw new Error("no view of " + op.op);
    }
  }

  /// The run @p id, checked to hold @p expected at @p offset, and to be
  /// exactly @p whole unless that is null. A page that differs from the
  /// session must not apply an edit made on text it does not show.
  function checkedRun(id, offset, expected, whole) {
    var run = byId(id);
    var text = run.textContent;
    if (
      (whole !== null && text !== whole) ||
      offset > text.length ||
      text.slice(offset, offset + expected.length) !== expected
    ) {
      throw new Error("run " + id + " does not hold what the op replaces");
    }
    return run;
  }

  /// The slide or drawing page of id @p id.
  function pageById(id) {
    var page =
      document.querySelector('[data-odr-page="' + id + '"]') ||
      removed.get(String(id));
    if (page === undefined || !page.hasAttribute("data-odr-page")) {
      throw new Error("no page " + id);
    }
    return page;
  }

  function attached(element) {
    if (element.parentNode === null) {
      throw new Error("the page took that element away already");
    }
    return element;
  }

  /// Puts back what the page took away, the element @p id names or one that
  /// holds it.
  function restoreStep(id) {
    var key = String(id);
    var element = removed.get(key);
    if (element === undefined) {
      removed.forEach(function (candidate, candidateKey) {
        if (
          element === undefined &&
          candidate.querySelector('[data-odr-id="' + key + '"]') !== null
        ) {
          element = candidate;
          key = candidateKey;
        }
      });
    }
    if (element === undefined) {
      throw new Error("no removed element " + id);
    }
    var styled = element.odrRemovedFrom.styled;
    var paragraph = null;
    return {
      ops: [],
      apply: function () {
        putReturning(element);
        paragraph = element.nodeName === "X-P" ? null : paragraphOf(element);
        if (styled !== null) {
          element.parentNode.insertBefore(styled, element.nextSibling);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
        removed.delete(key);
      },
      revert: function () {
        element.parentNode.removeChild(element);
        if (styled !== null) {
          styled.parentNode.removeChild(styled);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
        removed.set(key, element);
      },
    };
  }

  /// Applies another participant's transaction to the page, whole or not at
  /// all. The page's own undo history ends there.
  function applyRemote(ops) {
    dropPending();
    // its offset may not hold any more
    composedMark = null;
    return withView(function () {
      var applied = [];
      try {
        for (var i = 0; i < ops.length; ++i) {
          var step = remoteStep(ops[i]);
          if (step !== null) {
            step.apply();
            applied.push(step);
          }
        }
      } catch (error) {
        for (var j = applied.length - 1; j >= 0; --j) {
          applied[j].revert();
        }
        return false;
      }
      done.length = 0;
      undone.length = 0;
      markFrames();
      return true;
    });
  }

  /// The ops that take @p steps back, last first; null where one has none.
  function inverseOf(steps) {
    var ops = [];
    for (var i = steps.length - 1; i >= 0; --i) {
      for (var j = steps[i].ops.length - 1; j >= 0; --j) {
        var inverse = invertOp(steps[i].ops[j]);
        if (inverse === null) {
          return null;
        }
        ops.push(inverse);
      }
    }
    return ops;
  }

  /// The ops that do @p steps again after their inverse, which brings back
  /// what they created rather than creating it twice; null where one cannot,
  /// as rows a delete took for good.
  function redoOf(steps) {
    var ops = [];
    for (var i = 0; i < steps.length; ++i) {
      for (var j = 0; j < steps[i].ops.length; ++j) {
        var inverse = invertOp(steps[i].ops[j]);
        var again = inverse === null ? null : invertOp(inverse);
        if (again === null) {
          return null;
        }
        ops.push(again);
      }
    }
    return ops;
  }

  /// A copy of @p op carrying @p text: folding must not write into the
  /// operation its step hands over again after an undo and a redo.
  function withText(op, text) {
    var copy = {};
    for (var field in op) {
      if (Object.prototype.hasOwnProperty.call(op, field)) {
        copy[field] = op[field];
      }
    }
    copy.text = text;
    return copy;
  }

  // the fields an op names an element in
  var NAMING = ["id", "after", "before", "parent", "paragraph", "page"];

  /// The earlier operation of a kind in @p kinds on @p op's run. One of a
  /// kind in @p skips on that run lies between them harmlessly - its text and
  /// its style are independent - but any other operation naming the run
  /// stops the walk: a run put beside it takes what it holds at that moment.
  /// @p naming holds where in @p result an element is named, by its id.
  function foldable(result, naming, op, kinds, skips) {
    var places = naming.get(op.id) || [];
    for (var i = places.length - 1; i >= 0; --i) {
      var earlier = result[places[i]];
      if (earlier.id === op.id && kinds.indexOf(earlier.op) !== -1) {
        return places[i];
      }
      if (earlier.id !== op.id || skips.indexOf(earlier.op) === -1) {
        return -1;
      }
    }
    return -1;
  }

  /// @p over's keys written over @p base's.
  function merged(base, over) {
    var result = {};
    var key;
    for (key in base) {
      if (Object.prototype.hasOwnProperty.call(base, key)) {
        result[key] = base[key];
      }
    }
    for (key in over) {
      if (Object.prototype.hasOwnProperty.call(over, key)) {
        result[key] = over[key];
      }
    }
    return result;
  }

  /// @p earlier with @p later's keys written over it: the first value each
  /// key had, and the last it was given.
  function withStyle(earlier, later) {
    return {
      op: earlier.op,
      id: earlier.id,
      from: merged(later.from, earlier.from),
      style: merged(earlier.style, later.style),
    };
  }

  // what a text op's run held before and after the step that made it, by op
  var texts = new WeakMap();

  var TEXT_OPS = ["setText", "insertText", "deleteText"];

  /// The text @p op's run held before it, a fold of earlier ones included.
  function textBefore(op) {
    return op.op === "setText" ? op.from : texts.get(op).before;
  }

  /// Folds what a save need not carry: several edits to one run are one
  /// `setText` from the text it started at to the one it ends at, a run
  /// created and typed into is one insert, and two marks on one run, or two
  /// styles of one paragraph, are one where the later keys win. The result is
  /// still invertible.
  function coalesce(ops) {
    var result = [];
    var naming = new Map();
    for (var i = 0; i < ops.length; ++i) {
      var op = ops[i];
      var at = -1;
      if (TEXT_OPS.indexOf(op.op) !== -1) {
        at = foldable(result, naming, op, ["insertRun"].concat(TEXT_OPS), [
          "setTextStyle",
        ]);
        if (at !== -1) {
          var after = texts.get(op).after;
          var earlier = result[at];
          result[at] =
            earlier.op === "insertRun"
              ? withText(earlier, after)
              : { op: "setText", id: op.id, from: textBefore(earlier), text: after };
          continue;
        }
      }
      if (op.op === "setTextStyle") {
        at = foldable(result, naming, op, ["setTextStyle"], TEXT_OPS);
        if (at !== -1) {
          result[at] = withStyle(result[at], op);
          continue;
        }
      }
      if (op.op === "setParagraphStyle") {
        at = foldable(result, naming, op, ["setParagraphStyle"], []);
        if (at !== -1) {
          result[at] = withStyle(result[at], op);
          continue;
        }
      }
      NAMING.forEach(function (field) {
        if (op[field] === undefined) {
          return;
        }
        var places = naming.get(op[field]) || [];
        if (places[places.length - 1] !== result.length) {
          places.push(result.length);
          naming.set(op[field], places);
        }
      });
      result.push(op);
    }
    return result;
  }

  function operations() {
    var ops = [];
    for (var i = 0; i < done.length; ++i) {
      for (var j = 0; j < done[i].ops.length; ++j) {
        ops.push(done[i].ops[j]);
      }
    }
    return coalesce(ops);
  }

  // -------------------------------------------------------------- mutations

  /// The `deleteText` and `insertText` that turn @p before into @p after in
  /// run @p id.
  function textOps(id, before, after) {
    var ops = [];
    var difference = odr.editing.textDifference(before, after);
    var offset = difference.offset;
    if (difference.deleted !== "") {
      ops.push({ op: "deleteText", id: id, offset: offset, text: difference.deleted });
    }
    if (difference.inserted !== "") {
      ops.push({ op: "insertText", id: id, offset: offset, text: difference.inserted });
    }
    ops.forEach(function (op) {
      texts.set(op, { before: before, after: after });
    });
    return ops;
  }

  function setRunText(run, text) {
    var before = run.textContent;
    if (text === before) {
      return null; // an edit that changes nothing is not an operation
    }
    return {
      ops: textOps(idOf(run), before, text),
      apply: function () {
        run.textContent = text;
      },
      revert: function () {
        run.textContent = before;
      },
    };
  }

  /// A run beside @p anchor, cloned from it so it lands in the same parent -
  /// which is what gives it the same style on replay.
  /// @p given is the id another participant created it under; else a fresh
  /// one. The same holds for every builder that creates.
  function insertRun(anchor, where, text, given) {
    var id = given === undefined ? mint() : given;
    var run = shellCopy(anchor, id);
    run.textContent = text;
    var op = { op: "insertRun", text: text, id: id };
    op[where] = idOf(anchor);
    return {
      run: run,
      ops: [op],
      apply: function () {
        anchor.parentNode.insertBefore(
          run,
          where === "after" ? anchor.nextSibling : anchor
        );
      },
      revert: function () {
        run.parentNode.removeChild(run);
      },
    };
  }

  /// The first run of a paragraph that holds none: what a reader types into
  /// after Enter.
  function appendRun(paragraph, text, given) {
    var id = given === undefined ? mint() : given;
    var run = document.createElement("x-s");
    run.setAttribute("data-odr-id", String(id));
    run.textContent = text;
    return {
      run: run,
      ops: [{ op: "insertRun", parent: idOf(paragraph), text: text, id: id }],
      apply: function () {
        // ahead of the line box, which is the paragraph's last child
        paragraph.insertBefore(run, paragraph.lastChild);
        refreshLineBox(paragraph);
      },
      revert: function () {
        paragraph.removeChild(run);
        refreshLineBox(paragraph);
      },
    };
  }

  /// A line break beside the run @p anchor, or last in the paragraph
  /// @p anchor where @p where is `"parent"`. The empty `x-s` after the `<br>`
  /// is what the renderer writes for the style of the line it opens.
  function insertLineBreak(anchor, where, given) {
    var id = given === undefined ? mint() : given;
    var lineBreak = document.createElement("br");
    lineBreak.setAttribute("data-odr-id", String(id));
    var styled = document.createElement("x-s");
    if (where !== "parent" && anchor.hasAttribute("style")) {
      styled.setAttribute("style", anchor.getAttribute("style"));
    }
    var paragraph = where === "parent" ? anchor : paragraphOf(anchor);
    var op = { op: "insertLineBreak", id: id };
    op[where] = idOf(anchor);
    return {
      element: lineBreak,
      ops: [op],
      apply: function () {
        var parent = where === "parent" ? anchor : anchor.parentNode;
        var before =
          where === "parent"
            ? lineBoxOf(anchor)
            : where === "after"
              ? anchor.nextSibling
              : anchor;
        parent.insertBefore(lineBreak, before);
        parent.insertBefore(styled, before);
        refreshLineBox(paragraph);
      },
      revert: function () {
        lineBreak.parentNode.removeChild(lineBreak);
        styled.parentNode.removeChild(styled);
        refreshLineBox(paragraph);
      },
    };
  }

  /// The frame the renderer draws around a picture of @p image, placed by
  /// @p style, the `img` filling it.
  function pictureFrame(image, id, style) {
    var frame = document.createElement("div");
    frame.setAttribute(
      "style",
      style + "width:" + image.width + ";height:" + image.height + ";"
    );
    frame.setAttribute("data-odr-id", String(id));
    var picture = document.createElement("img");
    picture.setAttribute(
      "style",
      "position:absolute;left:0;top:0;width:100%;height:100%"
    );
    picture.setAttribute("alt", "");
    picture.setAttribute("src", "data:" + image.type + ";base64," + image.data);
    frame.appendChild(picture);
    return frame;
  }

  /// The `insertImage` op of @p image, yet to be placed.
  function imageOp(image, id) {
    return {
      op: "insertImage",
      id: id,
      data: image.data,
      type: image.type,
      width: image.width,
      height: image.height,
    };
  }

  /// A picture of @p image (`{data, type, width, height}`) as a character,
  /// placed as `insertLineBreak` places a line break.
  function insertImage(anchor, where, image, given) {
    var id = given === undefined ? mint() : given;
    var frame = pictureFrame(
      image,
      id,
      "position:relative;display:inline-block;"
    );
    var paragraph = where === "parent" ? anchor : paragraphOf(anchor);
    var op = imageOp(image, id);
    op[where] = idOf(anchor);
    return {
      element: frame,
      ops: [op],
      apply: function () {
        var parent = where === "parent" ? anchor : anchor.parentNode;
        var before =
          where === "parent"
            ? lineBoxOf(anchor)
            : where === "after"
              ? anchor.nextSibling
              : anchor;
        parent.insertBefore(frame, before);
        refreshLineBox(paragraph);
      },
      revert: function () {
        frame.parentNode.removeChild(frame);
        refreshLineBox(paragraph);
      },
    };
  }

  /// A comment of @p note (`{author, date, text}`), placed as
  /// `insertLineBreak` places a line break; marked up as the render marks one.
  function insertAnnotation(anchor, where, note, given) {
    var id = given === undefined ? mint() : given;
    var marker = document.createElement("x-annotation");
    marker.setAttribute("tabindex", "0");
    marker.setAttribute("contenteditable", "false");
    marker.setAttribute("aria-label", "comment");
    marker.setAttribute("data-odr-id", id);
    var aside = marker.appendChild(document.createElement("aside"));
    aside.setAttribute("contenteditable", "true");
    var date = /^\d{4}-\d\d-\d\dT\d\d:\d\d/.test(note.date || "")
      ? note.date.slice(0, 10) + " " + note.date.slice(11, 16)
      : note.date || "";
    var head = [note.author || "", date].filter(Boolean).join(", ");
    if (head !== "") {
      var line = aside.appendChild(document.createElement("div"));
      line.className = "odr-annotation-head";
      line.setAttribute("contenteditable", "false");
      line.textContent = head;
    }
    // a local one names its paragraph and run, so its text edits at once;
    // another participant's has the names its op gave, if any
    var named = function (name) {
      return name !== undefined ? name : given === undefined ? mint() : null;
    };
    var text = aside.appendChild(document.createElement("x-p"));
    text.style.display = "block";
    var paragraphId = named(note.paragraph);
    if (paragraphId !== null) {
      text.setAttribute("data-odr-id", paragraphId);
    }
    var runId = null;
    if (note.text) {
      runId = named(note.run);
      var run = text.appendChild(document.createElement("x-s"));
      if (runId !== null) {
        run.setAttribute("data-odr-id", runId);
      }
      run.textContent = note.text;
    }
    text.appendChild(document.createElement(note.text ? "wbr" : "br"));

    var paragraph = where === "parent" ? anchor : paragraphOf(anchor);
    var op = {
      op: "insertAnnotation",
      id: id,
      author: note.author || "",
      date: note.date || "",
      text: note.text || "",
    };
    if (paragraphId !== null) {
      op.paragraph = paragraphId;
    }
    if (runId !== null) {
      op.run = runId;
    }
    op[where] = idOf(anchor);
    return {
      element: marker,
      ops: [op],
      apply: function () {
        var parent = where === "parent" ? anchor : anchor.parentNode;
        var before =
          where === "parent"
            ? lineBoxOf(anchor)
            : where === "after"
              ? anchor.nextSibling
              : anchor;
        parent.insertBefore(marker, before);
        refreshLineBox(paragraph);
      },
      revert: function () {
        marker.parentNode.removeChild(marker);
        refreshLineBox(paragraph);
      },
    };
  }

  /// A picture of @p image on the slide or drawing page @p page, at
  /// `image.x` and `image.y`.
  function placeImage(page, image, given) {
    var id = given === undefined ? mint() : given;
    var frame = pictureFrame(
      image,
      id,
      "display:block;position:absolute;left:" +
        image.x +
        ";top:" +
        image.y +
        ";"
    );
    var op = imageOp(image, id);
    op.page = pageIdOf(page);
    op.x = image.x;
    op.y = image.y;
    return {
      element: frame,
      ops: [op],
      apply: function () {
        page.insertBefore(frame, given === undefined ? null : unordered(page));
      },
      revert: function () {
        page.removeChild(frame);
      },
    };
  }

  /// The first child of @p layer that waits for the session's answer: what
  /// another participant put there lies under it. Null for none.
  function unordered(layer) {
    return (
      Array.prototype.find.call(layer.children, function (child) {
        return sent.inserted(child.getAttribute("data-odr-id"));
      }) || null
    );
  }

  /// @p stroke, as `strokeFrame` takes it, on @p layer: a page, or a paragraph,
  /// ahead of whose text it then stands as in the file.
  function insertStroke(layer, stroke, given) {
    var onPage = layer.hasAttribute("data-odr-page");
    var id = given === undefined ? mint() : given;
    var op = {
      op: "insertStroke",
      id: id,
      points: stroke.points,
      color: stroke.color,
      width: stroke.width,
    };
    if (onPage) {
      op.page = pageIdOf(layer);
    } else {
      op.paragraph = idOf(layer);
    }
    var frame = odr.editing.strokeFrame(stroke);
    frame.setAttribute("data-odr-id", String(id));
    return {
      element: frame,
      ops: [op],
      apply: function () {
        var own = given === undefined ? null : unordered(layer);
        var next = onPage ? own : layer.firstChild;
        // past the lines drawn before, to lie over them
        while (
          !onPage &&
          next !== own &&
          next !== null &&
          next.nodeType === 1 &&
          (next.matches(MARKER) || takesNoRoom(next))
        ) {
          next = next.nextSibling;
        }
        layer.insertBefore(frame, next);
      },
      revert: function () {
        frame.remove();
      },
    };
  }

  /// A table of @p rows by @p columns before @p paragraph, drawn as the
  /// renderer draws the one core writes: as wide as the text, in columns of
  /// one width, plain borders, an empty paragraph in each cell.
  function insertTableBefore(paragraph, rows, columns, given, paragraphs) {
    var id = given === undefined ? mint() : given;
    var ids = [];
    var table = document.createElement("table");
    table.setAttribute("cellpadding", "0");
    table.setAttribute("border", "0");
    table.setAttribute("cellspacing", "0");
    table.setAttribute("data-odr-id", String(id));
    table.style.width = "100%";
    if (document.body.getAttribute("data-odr-table-layout") === "fixed") {
      table.style.tableLayout = "fixed";
      table.style.overflowWrap = "break-word";
    }
    for (var column = 0; column < columns; ++column) {
      table.appendChild(document.createElement("col")).style.width =
        100 / columns + "%";
    }
    for (var row = 0; row < rows; ++row) {
      var line = table.appendChild(document.createElement("tr"));
      for (column = 0; column < columns; ++column) {
        var cell = line.appendChild(document.createElement("td"));
        cell.setAttribute(
          "style",
          "padding:0.097cm;border:0.5pt solid #000000;"
        );
        var inner = cell.appendChild(document.createElement("x-p"));
        var made = paragraphs === undefined ? mint() : paragraphs[ids.length];
        inner.setAttribute("style", "display:block;");
        inner.setAttribute("data-odr-id", String(made));
        inner.appendChild(document.createElement("br"));
        ids.push(made);
      }
    }
    return {
      element: table,
      ops: [
        {
          op: "insertTable",
          before: idOf(paragraph),
          rows: rows,
          columns: columns,
          id: id,
          paragraphs: ids,
        },
      ],
      apply: function () {
        paragraph.parentNode.insertBefore(table, paragraph);
      },
      revert: function () {
        table.parentNode.removeChild(table);
      },
    };
  }

  /// The grid of @p table: for each row and column the cell there, with the
  /// row and column it starts at. Null for a table whose rows leave a hole
  /// or fill grids of different widths.
  function tableGrid(table) {
    var rows = table.rows;
    var grid = [];
    for (var r = 0; r < rows.length; ++r) {
      grid.push([]);
    }
    for (r = 0; r < rows.length; ++r) {
      var column = 0;
      for (var i = 0; i < rows[r].cells.length; ++i) {
        var cell = rows[r].cells[i];
        while (grid[r][column] !== undefined) {
          ++column;
        }
        var bottom = Math.min(rows.length, r + cell.rowSpan);
        for (var below = r; below < bottom; ++below) {
          for (var right = column; right < column + cell.colSpan; ++right) {
            grid[below][right] = { cell: cell, row: r, column: column };
          }
        }
        column += cell.colSpan;
      }
    }
    var width = rows.length > 0 ? grid[0].length : 0;
    for (r = 0; r < grid.length; ++r) {
      if (grid[r].length !== width || grid[r].indexOf(undefined) >= 0) {
        return null;
      }
    }
    return width > 0 ? grid : null;
  }

  /// An empty cell in the style of @p like spanning @p columns, its
  /// paragraph @p id.
  function emptyCell(like, columns, id) {
    var cell = document.createElement("td");
    if (like.hasAttribute("style")) {
      cell.setAttribute("style", like.getAttribute("style"));
    }
    if (columns > 1) {
      cell.colSpan = columns;
    }
    var paragraph = cell.appendChild(document.createElement("x-p"));
    var model = like.querySelector("x-p");
    ["class", "style"].forEach(function (name) {
      if (model !== null && model.hasAttribute(name)) {
        paragraph.setAttribute(name, model.getAttribute(name));
      }
    });
    if (!paragraph.hasAttribute("style")) {
      paragraph.setAttribute("style", "display:block;");
    }
    paragraph.setAttribute("data-odr-id", String(id));
    paragraph.appendChild(document.createElement("br"));
    return cell;
  }

  /// The paragraph names @p given lists, else new ones.
  function namer(given) {
    var ids = [];
    return {
      ids: ids,
      next: function () {
        var id = given === undefined ? mint() : given[ids.length];
        ids.push(id);
        return id;
      },
    };
  }

  /// Inserts @p count rows at @p row of @p table, as `Table::insert_rows`
  /// does; the new cells' paragraphs named @p given.
  function insertRowsAt(table, row, count, given) {
    var grid = tableGrid(table);
    var rows = table.rows;
    var like = Math.min(row, rows.length - 1);
    var names = namer(given);
    var lines = [];
    var grown = [];
    for (var k = 0; k < count; ++k) {
      var line = document.createElement("tr");
      if (rows[like].hasAttribute("style")) {
        line.setAttribute("style", rows[like].getAttribute("style"));
      }
      for (var column = 0; column < grid[like].length; ++column) {
        var owner = grid[like][column];
        if (owner.row < row && owner.row + owner.cell.rowSpan > row) {
          if (k === 0 && owner.column === column) {
            grown.push(owner.cell);
          }
        } else if (owner.row !== like || owner.column === column) {
          line.appendChild(
            emptyCell(
              owner.cell,
              owner.row === like ? owner.cell.colSpan : 1,
              names.next()
            )
          );
        }
      }
      lines.push(line);
    }
    var last = rows[rows.length - 1];
    var before = row < rows.length ? rows[row] : last.nextSibling;
    var parent = row < rows.length ? rows[row].parentNode : last.parentNode;
    return {
      ops: [
        {
          op: "insertRows",
          id: idOf(table),
          row: row,
          count: count,
          paragraphs: names.ids,
        },
      ],
      apply: function () {
        lines.forEach(function (line) {
          parent.insertBefore(line, before);
        });
        grown.forEach(function (cell) {
          cell.rowSpan += count;
        });
      },
      revert: function () {
        lines.forEach(function (line) {
          parent.removeChild(line);
        });
        grown.forEach(function (cell) {
          cell.rowSpan -= count;
        });
      },
    };
  }

  /// Inserts @p count columns at @p column of @p table, as
  /// `Table::insert_columns` does.
  function insertColumnsAt(table, column, count, given) {
    var grid = tableGrid(table);
    var width = grid[0].length;
    var like = Math.min(column, width - 1);
    var names = namer(given);
    var placed = [];
    var grown = [];
    for (var r = 0; r < grid.length; ++r) {
      var owner = grid[r][like];
      if (
        owner.column < column &&
        owner.column + owner.cell.colSpan > column
      ) {
        if (owner.row === r) {
          grown.push(owner.cell);
        }
        continue;
      }
      var before = null;
      for (var c = column; c < width && before === null; ++c) {
        if (grid[r][c].row === r && grid[r][c].column === c) {
          before = grid[r][c].cell;
        }
      }
      for (var k = 0; k < count; ++k) {
        placed.push({
          cell: emptyCell(owner.cell, 1, names.next()),
          row: table.rows[r],
          before: before,
        });
      }
    }
    var columns = table.querySelectorAll(
      ":scope > col, :scope > colgroup > col"
    );
    var definitions = [];
    for (k = 0; columns.length > 0 && k < count; ++k) {
      definitions.push(columns[like].cloneNode(false));
    }
    return {
      ops: [
        {
          op: "insertColumns",
          id: idOf(table),
          column: column,
          count: count,
          paragraphs: names.ids,
        },
      ],
      apply: function () {
        placed.forEach(function (place) {
          place.row.insertBefore(place.cell, place.before);
        });
        grown.forEach(function (cell) {
          cell.colSpan += count;
        });
        definitions.forEach(function (definition) {
          var at = columns[like];
          at.parentNode.insertBefore(
            definition,
            column < width ? columns[column] : at.nextSibling
          );
        });
      },
      revert: function () {
        placed.forEach(function (place) {
          place.row.removeChild(place.cell);
        });
        definitions.forEach(function (definition) {
          definition.parentNode.removeChild(definition);
        });
        grown.forEach(function (cell) {
          cell.colSpan -= count;
        });
      },
    };
  }

  /// Removes @p count rows or columns, by @p rows, from @p at on, as
  /// `Table::delete_rows` and `delete_columns` do; null where a cell starts
  /// among them and spans past them, or they are all there are.
  function deleteCellsAt(table, rows, at, count) {
    var grid = tableGrid(table);
    var size = rows ? grid.length : grid[0].length;
    if (count >= size) {
      return null;
    }
    var end = at + count;
    var gone = [];
    var shrunk = [];
    var seen = new Set();
    for (var r = 0; r < grid.length; ++r) {
      for (var c = 0; c < grid[r].length; ++c) {
        var owner = grid[r][c];
        if (owner.row !== r || owner.column !== c || seen.has(owner.cell)) {
          continue;
        }
        seen.add(owner.cell);
        var start = rows ? r : c;
        var span = rows ? owner.cell.rowSpan : owner.cell.colSpan;
        var stop = start + span;
        if (start >= at && start < end) {
          if (stop > end) {
            return null;
          }
          gone.push(owner.cell);
        } else if (start < at && stop > at) {
          shrunk.push({ cell: owner.cell, by: Math.min(stop, end) - at });
        }
      }
    }
    var removed = [];
    if (rows) {
      for (r = at; r < end; ++r) {
        removed.push(table.rows[r]);
      }
    } else {
      var columns = table.querySelectorAll(
        ":scope > col, :scope > colgroup > col"
      );
      for (c = at; c < end && c < columns.length; ++c) {
        removed.push(columns[c]);
      }
      removed = removed.concat(gone);
    }
    var places = removed.map(function (node) {
      return { node: node, parent: node.parentNode, next: node.nextSibling };
    });
    var name = rows ? "rowSpan" : "colSpan";
    var op = { op: rows ? "deleteRows" : "deleteColumns", id: idOf(table) };
    op[rows ? "row" : "column"] = at;
    op.count = count;
    return {
      ops: [op],
      apply: function () {
        places.forEach(function (place) {
          place.parent.removeChild(place.node);
        });
        shrunk.forEach(function (change) {
          change.cell[name] -= change.by;
        });
      },
      revert: function () {
        for (var i = places.length - 1; i >= 0; --i) {
          places[i].parent.insertBefore(places[i].node, places[i].next);
        }
        shrunk.forEach(function (change) {
          change.cell[name] += change.by;
        });
      },
    };
  }

  /// The step of another participant's row or column @p op; throws where
  /// this page cannot take it.
  function remoteTableStep(op) {
    var table = byId(op.id);
    var rows = op.op.endsWith("Rows");
    var at = rows ? op.row : op.column;
    var grid = table.tagName === "TABLE" ? tableGrid(table) : null;
    if (grid === null) {
      throw new Error("no table " + op.id);
    }
    var step = null;
    if (op.op === "insertRows") {
      step = insertRowsAt(table, at, op.count, op.paragraphs);
    } else if (op.op === "insertColumns") {
      step = insertColumnsAt(table, at, op.count, op.paragraphs);
    } else {
      step = deleteCellsAt(table, rows, at, op.count);
    }
    var made = step === null ? null : step.ops[0].paragraphs;
    if (step === null || (made !== undefined && made.length !==
        (op.paragraphs || []).length)) {
      throw new Error("a table edit this page cannot follow");
    }
    return step;
  }

  /// The empty, unaddressed `x-s` the renderer writes after line break
  /// @p element, or null.
  function styledLineOf(element) {
    var next = element.nextSibling;
    return element.nodeName === "BR" &&
      next !== null &&
      next.nodeName === "X-S" &&
      !next.hasAttribute("data-odr-id") &&
      next.firstChild === null
      ? next
      : null;
  }

  function removeElement(element) {
    var parent = element.parentNode;
    var styled = styledLineOf(element);
    var at = styled === null ? element.nextSibling : styled.nextSibling;
    var paragraph = element.nodeName === "BR" ? paragraphOf(element) : null;
    return {
      ops: [{ op: "removeElement", id: idOf(element) }],
      apply: function () {
        leaving(element);
        removed.set(String(idOf(element)), element);
        parent.removeChild(element);
        if (styled !== null) {
          parent.removeChild(styled);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
      },
      revert: function () {
        removed.delete(String(idOf(element)));
        putBack(parent, element, at);
        if (styled !== null) {
          parent.insertBefore(styled, element.nextSibling);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
      },
    };
  }

  /// Notes where @p element sits, for a restore the session sends.
  function leaving(element) {
    var styled = styledLineOf(element);
    element.odrRemovedFrom = {
      parent: element.parentNode,
      next: pastBlanks((styled || element).nextSibling),
      styled: styled,
    };
  }

  /// Puts @p element back where it left, as the core does: ahead of what
  /// followed it, wherever that went meanwhile. Throws where that is gone.
  function putReturning(element) {
    var from = element.odrRemovedFrom;
    while (
      from.next !== null &&
      from.next.parentNode === null &&
      from.next.odrRemovedFrom !== undefined
    ) {
      from = from.next.odrRemovedFrom;
    }
    var next = from.next;
    if (next !== null && next.parentNode === null && !isLineBox(next)) {
      throw new Error("what followed the element is gone");
    }
    var parent = next === null ? null : next.parentNode;
    putBack(parent === null ? from.parent : parent, element, next);
  }

  /// @p node or the first after it that is no space between elements, which
  /// stays where it is as an edit moves those.
  function pastBlanks(node) {
    while (node !== null && node.nodeType === 3 && !/\S/.test(node.data)) {
      node = node.nextSibling;
    }
    return node;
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

  /// Whether something other than the line box follows @p node.
  function followedByContent(node) {
    for (var next = node.nextSibling; next !== null; next = next.nextSibling) {
      if (!isLineBox(next)) {
        return true;
      }
    }
    return false;
  }

  /// Splits @p element after @p stays - one of its children, or null to move
  /// all of them - into a copy of itself, the one in @p copies on a redo, as
  /// later steps hold it. The line box is the paragraph's own and stays out of
  /// the move.
  function splitLevel(element, stays, id, undoLog, copies) {
    var copy = copies.get(element) || shellCopy(element, id);
    copies.set(element, copy);
    element.parentNode.insertBefore(copy, element.nextSibling);
    undoLog.push(function () {
      copy.textContent = "";
      copy.parentNode.removeChild(copy);
    });

    // What moved, in order, rather than a sibling captured per node: the one
    // after the last of them is the line box, which `refreshLineBox` replaces.
    var moved = [];
    var node = stays === null ? element.firstChild : stays.nextSibling;
    while (node !== null) {
      var next = node.nextSibling;
      if (!isLineBox(node) && !(node.matches && node.matches(MARKER))) {
        moved.push(node);
        copy.appendChild(node);
      }
      node = next;
    }
    undoLog.push(function () {
      var box = lineBoxOf(element);
      for (var i = 0; i < moved.length; ++i) {
        element.insertBefore(moved[i], box);
      }
    });
    return copy;
  }

  /// No `after` splits before every child, stated as an absent key.
  function splitOp(paragraph, after, id) {
    var op = { op: "splitParagraph", paragraph: idOf(paragraph), id: id };
    if (after !== null) {
      op.after = idOf(after);
    }
    return op;
  }

  /// Splits @p paragraph after @p after - one of its runs, or null to move
  /// everything. Every span and link on the way up is split too.
  function splitParagraph(paragraph, after, given) {
    var id = given === undefined ? mint() : given;
    var undoLog = [];
    var copies = new Map();
    var tail = null;

    return {
      get tail() {
        return tail;
      },
      ops: [splitOp(paragraph, after, id)],
      apply: function () {
        undoLog = [];
        var stays = after;
        var level = after === null ? paragraph : after.parentNode;
        while (level !== paragraph) {
          // as the core does: a wrapper with nothing after the cut stays whole
          if (followedByContent(stays)) {
            splitLevel(level, stays, null, undoLog, copies);
          }
          stays = level;
          level = level.parentNode;
        }
        tail = splitLevel(paragraph, stays, id, undoLog, copies);
        var unsplit = splitItem(paragraph, tail);
        if (unsplit !== null) {
          undoLog.push(unsplit);
        }
        refreshLineBox(paragraph);
        refreshLineBox(tail);
      },
      revert: function () {
        for (var i = undoLog.length - 1; i >= 0; --i) {
          undoLog[i]();
        }
        undoLog = [];
        refreshLineBox(paragraph);
        tail = null;
      },
    };
  }

  /// Moves the places of what was taken from the end of @p paragraph and of
  /// @p next as a merge joins them, @p moved what goes over. Answers what takes
  /// that back.
  function rejoin(paragraph, next, moved) {
    var changes = [];
    removed.forEach(function (element) {
      var from = element.odrRemovedFrom;
      var last = from.next === null || isLineBox(from.next);
      var first = from.parent === paragraph;
      if (!last || !(first ? moved.length > 0 : from.parent === next)) {
        return;
      }
      var now = Object.assign({}, from, {
        parent: paragraph,
        next: first ? moved[0] : null,
      });
      element.odrRemovedFrom = now;
      changes.push({ element: element, from: from, now: now });
    });
    return function () {
      changes.forEach(function (change) {
        if (change.element.odrRemovedFrom === change.now) {
          change.element.odrRemovedFrom = change.from;
        }
      });
    };
  }

  /// Splits @p paragraph after @p after, or before all of it where that is
  /// null, into @p back: the paragraph a merge took returns where it was, with
  /// the lists that left empty.
  function unmergeParagraph(paragraph, after, back) {
    var from = back.odrRemovedFrom;
    var undoLog = [];

    /// @p stays, or the last after it that no op names and the merge did not
    /// bring: what is left of @p paragraph there.
    function pastOwn(level, stays) {
      var node = stays === null ? level.firstChild : stays.nextSibling;
      while (
        node !== null &&
        !isLineBox(node) &&
        from.moved.indexOf(node) === -1 &&
        !(
          node.nodeType === 1 &&
          (node.hasAttribute("data-odr-id") ||
            node.querySelector("[data-odr-id]") !== null)
        )
      ) {
        stays = node;
        node = node.nextSibling;
      }
      return stays;
    }

    function revert() {
      for (var i = undoLog.length - 1; i >= 0; --i) {
        undoLog[i]();
      }
      undoLog = [];
      removed.set(String(idOf(back)), back);
      refreshLineBox(paragraph);
      renumber();
    }

    function putHeld(element) {
      putReturning(element);
      undoLog.push(function () {
        element.parentNode.removeChild(element);
      });
    }

    return {
      ops: [],
      apply: function () {
        if (from.moved === undefined) {
          throw new Error("no merge took that paragraph");
        }
        var stays = after;
        var level = after === null ? paragraph : after.parentNode;
        while (level !== paragraph) {
          stays = pastOwn(level, stays);
          if (followedByContent(stays)) {
            splitLevel(level, stays, null, undoLog, new Map());
          }
          stays = level;
          level = level.parentNode;
        }
        stays = pastOwn(paragraph, stays);
        try {
          from.holders.forEach(putHeld);
          putHeld(back);
          if (paragraphAfter(paragraph) !== back) {
            throw new Error("the merged paragraph does not follow");
          }
        } catch (error) {
          revert();
          throw error;
        }
        var node = stays === null ? paragraph.firstChild : stays.nextSibling;
        var moved = [];
        while (node !== null) {
          var next = node.nextSibling;
          if (!isLineBox(node) && !(node.matches && node.matches(MARKER))) {
            moved.push(node);
            back.insertBefore(node, lineBoxOf(back));
          }
          node = next;
        }
        undoLog.push(function () {
          var box = lineBoxOf(paragraph);
          moved.forEach(function (each) {
            paragraph.insertBefore(each, box);
          });
        });
        from.rejoined();
        removed.delete(String(idOf(back)));
        // taken from the end of @p paragraph since the merge
        removed.forEach(function (element) {
          var left = element.odrRemovedFrom;
          if (left.parent === paragraph && left.next === moved[0]) {
            left.next = null;
          }
        });
        refreshLineBox(paragraph);
        refreshLineBox(back);
        renumber();
      },
      revert: revert,
    };
  }

  /// @p paragraph takes the children of the paragraph after it, which goes.
  function mergeParagraph(paragraph) {
    var next = null;
    var listed = false;
    var undoLog = [];
    var op = {
      op: "mergeParagraph",
      paragraph: idOf(paragraph),
      next: idOf(paragraphAfter(paragraph)),
    };
    // its own, not one of a text box it holds
    var addressed = Array.prototype.filter.call(
      paragraph.querySelectorAll("[data-odr-id]"),
      function (element) {
        return element.parentElement.closest("x-p[data-odr-id]") === paragraph;
      }
    );
    merges.set(
      op,
      addressed.length === 0 ? null : idOf(addressed[addressed.length - 1])
    );
    return {
      ops: [op],
      apply: function () {
        undoLog = [];
        next = paragraphAfter(paragraph);
        var parent = next.parentNode;
        listed = isListBox(parent);
        var at = next.nextSibling;
        undoLog.push(function () {
          parent.insertBefore(next, at);
        });
        leaving(next);
        var from = next.odrRemovedFrom;
        from.moved = [];
        from.holders = [];

        var node = next.firstChild;
        while (node !== null) {
          var following = node.nextSibling;
          if (!isLineBox(node) && !(node.matches && node.matches(MARKER))) {
            (function (moved, from, back) {
              undoLog.push(function () {
                from.insertBefore(moved, back);
              });
            })(node, next, following);
            paragraph.insertBefore(node, paragraph.lastChild);
            from.moved.push(node);
          }
          node = following;
        }
        from.rejoined = rejoin(paragraph, next, from.moved);
        undoLog.push(from.rejoined);
        parent.removeChild(next);
        removed.set(String(idOf(next)), next);
        // as the core does: the item and the lists that leaves empty go
        var box = parent;
        while (isListBox(box) && box.firstElementChild === null) {
          (function (emptied, holder, after) {
            undoLog.push(function () {
              holder.insertBefore(emptied, after);
            });
          })(box, box.parentNode, box.nextSibling);
          leaving(box);
          from.holders.unshift(box);
          var above = box.parentNode;
          above.removeChild(box);
          box = above;
        }
        refreshLineBox(paragraph);
        if (listed) {
          renumber();
        }
      },
      revert: function () {
        removed.delete(String(idOf(next)));
        for (var i = undoLog.length - 1; i >= 0; --i) {
          undoLog[i]();
        }
        undoLog = [];
        refreshLineBox(paragraph);
        refreshLineBox(next);
        if (listed) {
          renumber();
        }
      },
    };
  }

  /// Puts @p element's `style` attribute back to @p before.
  function restoreStyle(element, before) {
    // Chrome serialises a declaration set through `style` into an empty
    // attribute after a bare `removeAttribute`, so it is stated first
    element.setAttribute("style", before === null ? "" : before);
    if (before === null) {
      element.removeAttribute("style");
    }
  }

  /// The colour @p run states or takes from what it is in, null for automatic
  /// or none; the computed one is also what a highlight, a link or the dark
  /// sheet makes of it. Where null gives a link's colour back, an automatic
  /// one is the black or white it shows.
  function statedColor(run) {
    for (var at = run; at !== null && at !== root; at = at.parentElement) {
      var color = at.style.color;
      if (/^var\(/.test(color) && run.closest("a") !== null &&
          odr.editing.automaticColor(run) === "inherit") {
        var shown = getComputedStyle(run).getPropertyValue("--odr-auto-color");
        return shown.trim() === "#ffffff" ? "#ffffff" : "#000000";
      }
      if (color !== "") {
        return hexOf(color);
      }
    }
    return null;
  }

  /// States @p style on @p run as the renderer writes it; undo puts the
  /// attribute back as it was.
  function setRunStyle(run, style) {
    var before = run.getAttribute("style");
    var shown = styleOf(run);
    shown.color = statedColor(run);
    // the dark sheet shows none
    shown.highlight = hexOf(run.style.backgroundColor);
    var from = {};
    for (var key in style) {
      if (Object.prototype.hasOwnProperty.call(style, key)) {
        from[key] = shown[key];
      }
    }
    // the wire has no unsized run
    if (from.size === null) {
      from.size = "12pt";
    }
    return {
      ops: [{ op: "setTextStyle", id: idOf(run), from: from, style: style }],
      apply: function () {
        paint(run, style);
      },
      revert: function () {
        restoreStyle(run, before);
      },
    };
  }

  /// States @p style on @p paragraph as `translate_paragraph_style` writes
  /// it, a null `indent` or `firstLine` taking its own away; undo puts the
  /// attribute back as it was.
  function setParagraphStyle(paragraph, style) {
    var before = paragraph.getAttribute("style");
    var from = {};
    if (style.align !== undefined) {
      from.align = alignOf(paragraph) || "left";
    }
    if (style.indent !== undefined) {
      from.indent =
        paragraph.style.marginLeft === ""
          ? null
          : centimetres(indentOf(paragraph));
    }
    if (style.firstLine !== undefined) {
      from.firstLine =
        paragraph.style.textIndent === ""
          ? null
          : centimetres(
              pixels(window.getComputedStyle(paragraph).textIndent, 0)
            );
    }
    return {
      ops: [
        { op: "setParagraphStyle", id: idOf(paragraph), from: from, style: style },
      ],
      apply: function () {
        if (style.align !== undefined) {
          paragraph.style.textAlign = style.align;
        }
        if (style.indent !== undefined) {
          paragraph.style.marginLeft = style.indent === null ? "" : style.indent;
        }
        if (style.firstLine !== undefined) {
          paragraph.style.textIndent =
            style.firstLine === null ? "" : style.firstLine;
        }
      },
      revert: function () {
        restoreStyle(paragraph, before);
      },
    };
  }

  function insertParagraph(after, given) {
    var id = given === undefined ? mint() : given;
    var paragraph = shellCopy(after, id);
    paragraph.appendChild(document.createElement("br"));
    return {
      paragraph: paragraph,
      ops: [{ op: "insertParagraph", after: idOf(after), id: id }],
      apply: function () {
        after.parentNode.insertBefore(paragraph, after.nextSibling);
      },
      revert: function () {
        paragraph.parentNode.removeChild(paragraph);
      },
    };
  }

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

  // the values of `align`, which `setParagraphStyle` carries
  var alignments = ["left", "center", "right", "justify"];

  // the input types an alignment chord raises, and the value each one states
  var aligning = {
    formatJustifyLeft: "left",
    formatJustifyCenter: "center",
    formatJustifyRight: "right",
    formatJustifyFull: "justify",
  };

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

  /// The first family of a computed `font-family`, unquoted.
  function familyOf(computed) {
    return odr.firstFontFamily(computed);
  }

  /// Where @p run sits against the baseline: `vertical-align` is not
  /// inherited, so a wrapper up to the paragraph may state it.
  function positionOf(run) {
    var at = run;
    for (; at !== null && at.tagName !== "X-P"; at = at.parentElement) {
      var align = window.getComputedStyle(at).verticalAlign;
      if (align === "super" || align === "sub") {
        return align;
      }
    }
    return "normal";
  }

  /// The style @p run shows, as the wire spells it; computed, so what a
  /// wrapper or the paragraph gives it counts.
  function styleOf(run) {
    var computed = window.getComputedStyle(run);
    var weight = computed.fontWeight;
    var lines = computed.textDecorationLine || computed.textDecoration || "";
    // the size the document states, not the one `odr.setTextScale` shows
    var px =
      parseFloat(computed.fontSize) /
      (odr.getTextScale ? odr.getTextScale() : 1);
    return {
      font: familyOf(computed.fontFamily),
      position: positionOf(run),
      bold: weight === "bold" || weight === "bolder" || Number(weight) >= 600,
      italic: computed.fontStyle === "italic" || computed.fontStyle === "oblique",
      underline: lines.indexOf("underline") !== -1,
      strikethrough: lines.indexOf("line-through") !== -1,
      highlight: hexOf(computed.backgroundColor),
      color: hexOf(computed.color),
      size: isNaN(px) ? null : String(Math.round(px * 75) / 100) + "pt",
    };
  }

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

  /// The alignment @p paragraph shows, as the wire spells it; `start` and
  /// `end` resolved against its direction.
  function alignOf(paragraph) {
    var computed = window.getComputedStyle(paragraph);
    var align = computed.textAlign;
    var rtl = computed.direction === "rtl";
    if (align === "start") {
      return rtl ? "right" : "left";
    }
    if (align === "end") {
      return rtl ? "left" : "right";
    }
    return alignments.indexOf(align) === -1 ? null : align;
  }

  /// The left margin @p paragraph shows, in pixels.
  function indentOf(paragraph) {
    return pixels(window.getComputedStyle(paragraph).marginLeft, 0);
  }

  /// Writes @p style into @p run's `style` attribute as `translate_text_style`
  /// does: one `text-decoration` for both lines, none for a highlight removed.
  function paint(run, style) {
    var css = run.style;
    if (style.bold !== undefined) {
      css.fontWeight = style.bold ? "bold" : "normal";
    }
    if (style.italic !== undefined) {
      css.fontStyle = style.italic ? "italic" : "normal";
    }
    if (style.underline !== undefined || style.strikethrough !== undefined) {
      var shown = styleOf(run);
      var underline =
        style.underline !== undefined ? style.underline : shown.underline;
      var strikethrough =
        style.strikethrough !== undefined
          ? style.strikethrough
          : shown.strikethrough;
      var lines = [];
      if (underline) {
        lines.push("underline");
      }
      if (strikethrough) {
        lines.push("line-through");
      }
      if (lines.length === 0) {
        css.removeProperty("text-decoration");
      } else {
        css.textDecoration = lines.join(" ");
      }
    }
    if (style.color === null) {
      css.color = odr.editing.automaticColor(run);
    } else if (style.color !== undefined) {
      css.color = style.color;
    }
    if (style.highlight !== undefined) {
      if (style.highlight === null) {
        css.removeProperty("background-color");
        css.removeProperty("--odr-auto-color");
      } else {
        css.backgroundColor = style.highlight;
        var rgb = parseInt(style.highlight.slice(1), 16);
        var dark = 299 * (rgb >> 16) + 587 * ((rgb >> 8) & 255) +
          114 * (rgb & 255) < 128000;
        css.setProperty("--odr-auto-color", dark ? "#ffffff" : "initial");
      }
    }
    if (style.size !== undefined) {
      css.fontSize = style.size;
    }
    if (style.font !== undefined) {
      css.fontFamily = '"' + style.font.replace(/["\\]/g, "\\$&") + '"';
    }
    if (style.position !== undefined) {
      css.verticalAlign =
        style.position === "normal" ? "baseline" : style.position;
    }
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

  /// Whether the file can hold @p name, a `format` key of
  /// `data-odr-formats` or an insert of `data-odr-inserts`; an attribute
  /// that is not there allows all.
  function offers(attribute, name) {
    var listed = document.body.getAttribute(attribute);
    return listed === null || listed.split(" ").indexOf(name) !== -1;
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
  var pending = null;
  var pendingAt = null;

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

  function dropPending() {
    pending = null;
    pendingAt = null;
  }

  /// Whether @p at is a collapsed caret still where a pending mark was set.
  function pendingApplies(at) {
    return (
      pending !== null &&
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
      restore(at.start);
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
    gesture += 1;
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
    gesture += 1;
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
        pending = pendingApplies(at) ? merged(pending, text) : text;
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
    return pendingApplies(at) ? merged(summary, pending) : summary;
  }

  // half an inch, as Word's buttons
  var INDENT_STEP = 48;
  // 22in, the most Word takes
  var MAX_INDENT = 2112;

  /// Moves the paragraphs the selection reaches a step in, or out where
  /// @p out: a list by a level, any other by `INDENT_STEP`.
  function shiftIndent(out) {
    finishComposition();
    return withView(function () {
      recordWritten();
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
      gesture += 1;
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
    var mark = pending;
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
    if (pending !== null && !pendingApplies(at)) {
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

  // the properties the renderer writes a frame's box into, by `setFrameBox`
  // key
  var boxProperties = { x: "left", y: "top", width: "width", height: "height" };

  /// States @p box, lengths by `setFrameBox` key, on @p frame.
  function setFrameBox(frame, box) {
    var before = {};
    var from = {};
    var shown = shownOf(frame);
    var laidOut = {
      x: shown.offsetLeft,
      y: shown.offsetTop,
      width: shown.offsetWidth,
      height: shown.offsetHeight,
    };
    Object.keys(box).forEach(function (key) {
      before[key] = frame.style[boxProperties[key]];
      // the op states a length also where the file leaves it open
      from[key] = /\d/.test(before[key])
        ? before[key]
        : centimetres(laidOut[key]);
    });
    var assign = function (lengths) {
      Object.keys(lengths).forEach(function (key) {
        frame.style[boxProperties[key]] = lengths[key];
      });
    };
    return {
      ops: [{ op: "setFrameBox", id: idOf(frame), from: from, box: box }],
      apply: function () {
        assign(box);
      },
      revert: function () {
        assign(before);
      },
    };
  }

  // the handles on the frame the selection holds whole, null for none
  var handles = null;

  /// Whether @p frame takes a place as well as a size: one the page places
  /// itself, as on a slide, not one in the flow of the text, nor one an odf
  /// transform places, which turns it about its corner.
  function isPlaced(frame) {
    return (
      frame.style.position === "absolute" &&
      !/^0(px)? 0(px)?/.test(frame.style.transformOrigin)
    );
  }

  /// What shows @p element of the model, itself outside a view's pages.
  function shownOf(element) {
    var view = viewAdapter();
    return view ? view.shown(element) : element;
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
    if (handles !== null && handles.parentNode === frame) {
      return;
    }
    if (handles !== null) {
      handles.parentNode.removeChild(handles);
      handles = null;
    }
    if (frame === null) {
      return;
    }
    handles = document.createElement("div");
    handles.className = "odr-frame-handles";
    handles.setAttribute("contenteditable", "false");
    var kinds = isPlaced(frame)
      ? ["move", "nw", "n", "ne", "e", "se", "s", "sw", "w"]
      : ["se"];
    kinds.forEach(function (kind) {
      var handle = document.createElement("div");
      handle.className = "odr-frame-handle";
      handle.setAttribute("data-odr-handle", kind);
      handles.appendChild(handle);
    });
    frame.appendChild(handles);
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

  // A handle resizes the frame from its edge, the move layer of a placed
  // frame moves it; the frame follows the pointer and the box is one edit,
  // on release. A press on the move layer that does not move puts the caret
  // where it was.
  root.addEventListener("pointerdown", function (event) {
    var kind =
      handles !== null && event.button === 0
        ? event.target.getAttribute("data-odr-handle")
        : null;
    if (kind === null || !handles.contains(event.target)) {
      return;
    }
    event.preventDefault();
    var frame = handles.parentNode;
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
        gesture += 1;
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
        handles.parentNode.removeChild(handles);
        handles = null;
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
        tableGesture(true, true, { after: true });
      }
      return;
    }
    finishComposition();
    withView(function () {
      restore({ paragraph: next.querySelector("x-p"), run: null, offset: 0 });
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
    finishComposition();
    withView(function () {
      recordWritten();
      if (list !== null) {
        return shiftLevels(paragraphs, event.shiftKey ? -1 : 1, at);
      }
      gesture += 1;
      var caret = typeOver(at, "\t", at);
      if (caret === null) {
        refuse(null, "range", at);
        return;
      }
      restore(caret);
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

  // ------------------------------------------------------------------ caret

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
    if (selection.rangeCount === 0 || !paragraph.contains(selection.focusNode)) {
      return showsNothing(paragraph);
    }
    var ahead = document.createRange();
    ahead.setStart(paragraph, 0);
    ahead.setEnd(selection.focusNode, selection.focusOffset);
    return (
      !holdsContent(ahead) && ahead.cloneContents().querySelector("img") === null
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
      { run: first === undefined ? null : first, paragraph: to }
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
      typeof event.getTargetRanges === "function" ? event.getTargetRanges() : [];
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
      }
    );
    if (shown.length !== 1 || shown[0].nodeName !== "BR") {
      return null;
    }
    return breaksOf(paragraph).filter(function (lineBreak) {
      return range.intersectsNode(lineBreak);
    })[0];
  }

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
        setRunText(start.run, head + text + end.run.textContent.slice(end.offset))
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
    return text === "" ? caret : replaceRange({ start: caret, end: caret }, text);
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
      }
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

  /// @p place with the line break or picture @p lineBreak for a delete key to
  /// take.
  function takingBreak(place, lineBreak) {
    return { start: place, end: place, lineBreak: lineBreak };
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
      end: { run: after.run, offset: step(after.run, 0, 1), paragraph: after.paragraph },
    };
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
  var composedMark = null;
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
    if (paragraph.textContent !== "" || paragraph.querySelector("img,br[data-odr-id]")) {
      return;
    }
    if (run === null) {
      gesture += 1;
      run = perform(appendRun(paragraph, "")).run;
      // the first text goes with it in one undo
      compositionGesture = gesture;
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
    gesture += 1;
    var outside = outOfScope(at);
    var caret = outside ? null : replaceRange(at, kept);
    if (caret === null) {
      refuse(null, outside ? "outOfScope" : "range", at);
      restore(at.start.run === null ? at.end : at.start);
      return;
    }
    // the first text goes with it in one undo
    compositionGesture = gesture;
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
      var run = at.lineBreak === undefined && at.boundary !== true ? at.start.run : null;
      var from = at.start.offset;
      var until = run === at.end.run ? at.end.offset : undefined;
      var kept = run === null ? "" : run.textContent.slice(from, until);
      withView(function () {
        gesture += 1;
        compositionGesture = gesture;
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
      places.unshift({ node: node, parent: node.parentNode, next: node.nextSibling });
    }
    unrecorded.push({
      run: run,
      paragraph: paragraphOf(run),
      places: places,
      before: run.textContent,
      // the first one's is what undo goes back to
      selection: unrecorded.length ? null : (viewAdapter() || plainView).capture(),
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
          next !== null && next.parentNode === place.parent ? next : null
        );
      }
    });
    var paragraph = entry.paragraph;
    Array.prototype.filter.call(paragraph.childNodes, isLineBox).forEach(function (box) {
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
    gesture = at.gesture;
    withView(function () {
      restore(replaceRange({ start: at.start, end: view ? at.end : at.start }, text));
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
    unrecorded.slice().reverse().forEach(function (entry) {
      if (!entry.run.isConnected) {
        putRunBack(entry);
        first = entry.run;
      }
    });
    if (first !== null && first.isConnected && paragraphOf(first).textContent === "") {
      caretInEmpty(first);
    }
    for (var i = 0; i < unrecorded.length; ++i) {
      var entry = unrecorded[i];
      var after = entry.run.textContent;
      if (after === entry.before) {
        continue;
      }
      if (!entry.run.isConnected) {
        odr.onError(odr.errorCodes.unnameableEdit, "an edit landed where no operation can name it");
        continue;
      }
      changes.push({ run: entry.run, before: entry.before, after: after });
    }
    unrecorded = [];
    if (changes.length === 0) {
      return;
    }
    if (compositionGesture === null) gesture += 1;
    else gesture = compositionGesture;
    record({
      selectionBefore: before,
      selectionAfter: viewAdapter() ? odr.documentView.capture() : null,
      ops: changes.reduce(function (ops, change) {
        return ops.concat(textOps(idOf(change.run), change.before, change.after));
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
      }
    });
    if (!viewAdapter()) compositionGesture = null;
  }

  root.addEventListener("compositionstart", function (event) {
    composing = false;
    committing = null;
    composedMark = null;
    if (odr.editing.isEnabled()) {
      var mark = pendingApplies(rangeOf({})) ? pending : null;
      if (!beginComposition()) {
        abortComposition(event);
        return;
      }
      composing = true;
      watchSelection();
      var at = mark === null ? null : rangeOf({});
      if (at !== null && at.start.run !== null) {
        composedMark = { mark: mark, start: at.start };
        dropPending();
      }
    }
  });

  root.addEventListener("input", function (event) {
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
  root.addEventListener("compositionend", function () {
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
    var composed = composedMark;
    composedMark = null;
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
    gesture = done.length > 0 ? done[done.length - 1].gesture : gesture + 1;
    withView(function () {
      var marked = markRange(
        { start: composed.start, end: at.start },
        composed.mark
      );
      if (marked !== null) {
        restore(marked.end);
      }
    });
  }

  root.addEventListener("beforeinput", function (event) {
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
    var measured = caret.getClientRects().length > 0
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
    gesture += 1;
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
      if (type === "deleteCompositionText" && at !== null && at.end.run !== null) {
        // a view keeps one gesture for all of a composition
        if (compositionGesture === null) compositionGesture = gesture;
        committing = {
          // the start may be stated as the end of the run before
          start: at.start.run === at.end.run ? at.start : { run: at.end.run, offset: 0, paragraph: at.end.paragraph },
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

    var covering = extending[type] === undefined
        ? at
        : extendForDelete(at, extending[type]);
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

  // -------------------------------------------------------------- structure

  // A new slide or text box clones a template, the renderer's output for what
  // an insert copies (`structure-editing.md` section 6).

  var FIXED_LENGTH = /^-?(\d+(\.\d+)?|\.\d+)(cm|mm|in|pt|pc|px)$/;

  function pages() {
    return Array.prototype.slice.call(
      document.querySelectorAll(".odr-pages > [data-odr-page]")
    );
  }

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
    text.querySelectorAll(
      view ? "x-p[data-odr-source-id]" : "x-p[data-odr-id]"
    ).forEach(function (paragraph) {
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
        Math.max(box.top - event.clientY, 0, event.clientY - box.bottom)
      );
      if (away < least) {
        nearest = paragraph;
        least = away;
      }
    });
    return nearest;
  }

  function slideTemplates() {
    return Array.prototype.slice.call(
      document.querySelectorAll("template.odr-slide-template")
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

  /// A clone of @p template: a created id on each element its @p attributes
  /// list, every other id dropped. @p given holds the ids per attribute that
  /// another participant created them under, null for fresh ones.
  function instantiate(template, attributes, given) {
    var fragment = template.content.cloneNode(true);
    var fresh = {};
    var minted = {};
    attributes.forEach(function (attribute) {
      minted[attribute] = (template.getAttribute(attribute) || "")
        .split(" ")
        .filter(function (id) {
          return id !== "";
        })
        .map(function (id, at) {
          var element = fragment.querySelector('[data-odr-id="' + id + '"]');
          var created = given === null ? mint() : given[attribute][at];
          if (element !== null) {
            fresh[created] = element;
          }
          return created;
        });
    });
    Array.prototype.forEach.call(
      fragment.querySelectorAll("[data-odr-id]"),
      function (element) {
        element.removeAttribute("data-odr-id");
      },
    );
    Object.keys(fresh).forEach(function (id) {
      fresh[id].setAttribute("data-odr-id", id);
    });
    return { fragment: fragment, ids: minted, elements: fresh };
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

    gesture += 1;
    var slide = perform(slideInsertion(index, layout)).slide;
    // under a single-page layout, the slide becomes the one shown
    if (odr.chunks !== undefined) {
      odr.chunks.show(slide);
    }
    slide.scrollIntoView({ block: "nearest" });
    caretInto(slide);
    return true;
  }

  /// The step that puts a slide of the @p layout -th template at @p index;
  /// @p given is the op of another participant's, for its ids.
  function slideInsertion(index, layout, given) {
    var all = pages();
    var page = instantiate(
      slideTemplates()[layout],
      ["data-odr-frames", "data-odr-paragraphs"],
      given === undefined
        ? null
        : {
            "data-odr-frames": given.frames,
            "data-odr-paragraphs": given.paragraphs,
          }
    );
    var id = given === undefined ? mint() : given.id;
    var slide = page.fragment.querySelector(".odr-page-outer");
    slide.setAttribute("data-odr-page", String(id));
    // a page background's rule may come with it
    var nodes = Array.prototype.slice.call(page.fragment.childNodes);
    var parent = all[0].parentNode;
    var before = index < all.length ? all[index] : all[all.length - 1].nextSibling;
    return {
      slide: slide,
      ops: [
        {
          op: "insertSlide",
          index: index,
          layout: layout,
          id: id,
          frames: page.ids["data-odr-frames"],
          paragraphs: page.ids["data-odr-paragraphs"],
        },
      ],
      apply: function () {
        nodes.forEach(function (node) {
          parent.insertBefore(node, before);
        });
      },
      revert: function () {
        nodes.forEach(function (node) {
          parent.removeChild(node);
        });
      },
    };
  }

  /// The slide a removal or a move takes: the @p page -th, else `gesturePage`.
  /// Null on a page without slide templates, which is no presentation or a view
  /// of one slide.
  function slideOf(request) {
    if (slideTemplates().length === 0) {
      return null;
    }
    var slide = request.page === undefined ? gesturePage() : pages()[request.page];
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

    gesture += 1;
    var neighbour = slide.nextElementSibling || slide.previousElementSibling;
    perform(slideRemoval(slide));
    if (neighbour !== null && neighbour.hasAttribute("data-odr-page")) {
      caretInto(neighbour);
    }
    return true;
  }

  function slideRemoval(slide) {
    var parent = slide.parentNode;
    var next = slide.nextSibling;
    var id = pageIdOf(slide);
    return {
      ops: [{ op: "removeSlide", page: id }],
      apply: function () {
        leaving(slide);
        removed.set(String(id), slide);
        parent.removeChild(slide);
      },
      revert: function () {
        removed.delete(String(id));
        parent.insertBefore(slide, next);
      },
    };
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

    gesture += 1;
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

  function slideMove(slide, index) {
    var parent = slide.parentNode;
    var next = slide.nextSibling;
    var all = pages();
    var others = all.filter(function (page) {
      return page !== slide;
    });
    var before = index < others.length ? others[index] : others[others.length - 1].nextSibling;
    return {
      ops: [
        {
          op: "moveSlide",
          page: pageIdOf(slide),
          from: all.indexOf(slide),
          index: index,
        },
      ],
      apply: function () {
        parent.insertBefore(slide, before);
      },
      revert: function () {
        parent.insertBefore(slide, next);
      },
    };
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

    gesture += 1;
    caretInto(perform(textBoxInsertion(page, box)).frame);
    return true;
  }

  /// The step that puts a text box at @p box on @p page; @p given is the op
  /// of another participant's, for its ids.
  function textBoxInsertion(page, box, given) {
    var made = instantiate(
      document.querySelector("template.odr-text-box-template"),
      ["data-odr-frame", "data-odr-paragraph"],
      given === undefined
        ? null
        : {
            "data-odr-frame": [given.id],
            "data-odr-paragraph": [given.paragraph],
          }
    );
    var frameId = made.ids["data-odr-frame"][0];
    var frame = made.elements[frameId];
    frame.style.left = box.x;
    frame.style.top = box.y;
    frame.style.width = box.width;
    frame.style.height = box.height;
    return {
      frame: frame,
      ops: [
        {
          op: "insertTextBox",
          page: pageIdOf(page),
          x: box.x,
          y: box.y,
          width: box.width,
          height: box.height,
          id: frameId,
          paragraph: made.ids["data-odr-paragraph"][0],
        },
      ],
      apply: function () {
        page.insertBefore(frame, given === undefined ? null : unordered(page));
      },
      revert: function () {
        page.removeChild(frame);
      },
    };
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
      }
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

  /// The object @p range holds and nothing else: a picture, a frame on a
  /// slide or a table, which takes along the frame it is all of, as
  /// `Document::remove` does; null for any other range.
  function wholeIn(range) {
    var picture = frameOf(range);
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
      return child !== handles;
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

  /// Removes @p element, which the selection holds whole.
  function removeWhole(element) {
    gesture += 1;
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

  /// The element the selection starts in that matches @p selector, null for
  /// none in the document.
  function selectedIn(selector) {
    var selection = window.getSelection();
    var node = selection === null ? null : selection.anchorNode;
    var view = viewAdapter();
    if (view && node !== null) {
      var point = view.sourceBoundary(
        view.sourcePoint(node, selection.anchorOffset)
      );
      node = point && point[0];
    }
    var element =
      node === null || node.nodeType === 1 ? node : node.parentElement;
    var found = element === null ? null : element.closest(selector);
    return found !== null && root.contains(found) ? found : null;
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
      if (![image.x, image.y].every(function (length) {
        return typeof length === "string" && FIXED_LENGTH.test(length);
      })) {
        odr.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      gesture += 1;
      var placed = perform(placeImage(page, image));
      selectWhole(placed.element);
      return true;
    }

    var at = rangeOf({});
    if (at === null || outOfScope(at)) {
      refuse(null, at === null ? "range" : "outOfScope", at);
      return false;
    }
    gesture += 1;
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
    gesture += 1;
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
            count
          )
        : deleteCellsAt(table, rows, start, span);
      if (step === null) {
        odr.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      gesture += 1;
      perform(step);
      var made = step.ops[0].paragraphs;
      var landing = null;
      if (!inserts) {
        grid = tableGrid(table);
        landing = grid[Math.min(row, grid.length - 1)][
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
    gesture += 1;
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
      var range = view ? view.inputRange(selection.getRangeAt(0)) : selection.getRangeAt(0);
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
      document.querySelectorAll('[data-odr-source-id="' + String(id) + '"]')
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
      var slide = document.querySelector('[data-odr-page="' + String(selection.slide) + '"]');
      return { ranges: ranges, caret: caret, boxes: slide === null ? [] : [slide], target: slide };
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
    var target = at === null ? null : at[0].nodeType === 1 ? at[0] : at[0].parentElement;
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
      client = id;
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
        gesture += 1;
        perform(insertStroke(model, stroke));
      },
      erase: function (frames) {
        gesture += 1;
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
        for (var at = done.length - 1; at >= 0 && done[at].gesture === taken; --at) {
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
        while (undone.length > 0 && undone[undone.length - 1].gesture === given) {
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
})();
