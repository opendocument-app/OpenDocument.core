// Lists: their labels and numbers, counted as the core does, and the changes
// of what is in one.
(function () {
  "use strict";

  var odr = window.odr;
  var shared = odr.documentEditor;
  if (shared === undefined) {
    return;
  }

  // of `document-model.js`
  var modelRoot = shared.modelRoot;
  var idOf = shared.idOf;
  var runsOf = shared.runsOf;
  var shellCopy = shared.shellCopy;
  var isListBox = shared.isListBox;
  var paragraphAfter = shared.paragraphAfter;
  var paragraphBefore = shared.paragraphBefore;
  var putBack = shared.putBack;
  var indentOf = shared.indentOf;
  var offers = shared.offers;
  var centimetres = shared.centimetres;

  // ------------------------------------------------------------------ lists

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
      shared.perform(
        shared.setParagraphStyle(paragraph, { indent: null, firstLine: null })
      );
    }
    shared.perform(step);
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
      shared.continuations.add(op);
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

  Object.assign(shared, {
    renumber: renumber,
    splitItem: splitItem,
    isOrdered: isOrdered,
    topListOf: topListOf,
    definitionOf: definitionOf,
    styleNameOf: styleNameOf,
    listOf: listOf,
    isBare: isBare,
    definitionFor: definitionFor,
    deepestFor: deepestFor,
    setParagraphList: setParagraphList,
    enterList: enterList,
    paragraphsOfList: paragraphsOfList,
    listStartOf: listStartOf,
    listLabelOf: listLabelOf,
    setListLabel: setListLabel,
    setListStart: setListStart,
  });
})();
