// `odr.readAloud`: what is read next, and where the voice is. The host
// speaks; the page walks its own text, a block at a time, and highlights
// what the host says it is at (`docs/design/read-aloud.md`).
(function () {
  "use strict";

  var odr = (window.odr = window.odr || {});

  // UTF-16 units: under what any engine takes at once (Android's is 4000),
  // and short enough that `previous` does not go back far. A longer block
  // goes in parts, cut at the end of a sentence.
  var LIMIT = 1000;
  var CHUNK_TIMEOUT = 10000;
  // the reader's own scroll wins over following the voice for this long
  var SCROLLED_AWAY = 5000;

  // what the renderer writes where the document describes no picture
  var PLACEHOLDERS = {
    "Error: image not found or unsupported": true,
    "external image not loaded": true,
  };
  var MARGINALS =
    ".odr-page-header, .odr-page-footer, .odr-pagination-header, .odr-pagination-footer";
  var SENTENCE_END = /[.!?…。！？]["'”’»)\]]*\s*$/;

  var blocks = odr.blocks;

  // Headers and footers are left out, and a list's markers: a voice
  // spells a bullet's glyph, and runs a number into the item's first word.
  function reject(element) {
    return (
      element.hidden ||
      element.style.display === "none" ||
      element.matches(MARGINALS) ||
      element.classList.contains("odr-list-marker")
    );
  }

  // A picture is read by its description, a line break as the space it
  // shows. A chunk that has not loaded is visited for nothing, so the walk
  // can load it before it goes on.
  function atom(element) {
    if (element.hasAttribute("data-odr-chunk-src")) {
      return "";
    }
    if (element.nodeName === "BR") {
      return " ";
    }
    if (element.nodeName === "IMG") {
      var alt = (element.getAttribute("alt") || "").trim();
      return alt === "" || PLACEHOLDERS[alt] === true ? null : " " + alt + " ";
    }
    return null;
  }

  var options = { reject: reject, atom: atom };

  function pending(node) {
    return (
      node.nodeType === Node.ELEMENT_NODE &&
      node.hasAttribute("data-odr-chunk-src")
    );
  }

  /// What is read: the sheet shown, of a workbook; the source of a
  /// paginated view, which holds all of the text and never changes for a
  /// relayout; else the page.
  function rootOf() {
    if (odr.sheet !== undefined && odr.sheet !== null) {
      return sheetShown().table;
    }
    var view = odr.documentView;
    return view !== undefined && view.source ? view.source : document.body;
  }

  /// The sheet pinned, else the first in view, else the one `odr.sheet`
  /// names: in a continuous layout every sheet shows, one under the other.
  function sheetShown() {
    var sheets = odr.sheets || [];
    for (var i = 0; i < sheets.length; ++i) {
      if (sheets[i].pinned() !== null) {
        return sheets[i];
      }
    }
    for (var j = 0; j < sheets.length; ++j) {
      var rect = sheets[j].table.getBoundingClientRect();
      if (rect.height > 0 && rect.bottom > 0 && rect.top < window.innerHeight) {
        return sheets[j];
      }
    }
    return odr.sheet;
  }

  /// A slide, which a presentation reads one at a time. A pdf page or a
  /// sheet is not in `.odr-pages`.
  function slideOf(node) {
    var element =
      node.nodeType === Node.ELEMENT_NODE ? node : node.parentElement;
    var page = element === null ? null : element.closest(".odr-page");
    return page !== null &&
      page.parentElement !== null &&
      page.parentElement.classList.contains("odr-pages") &&
      !page.parentElement.classList.contains("odr-pagination-column")
      ? page
      : null;
  }

  function lastDescendant(node) {
    while (node.lastChild !== null) {
      node = node.lastChild;
    }
    return node;
  }

  function loadChunk(chunk) {
    if (odr.chunks === undefined || typeof odr.chunks.load !== "function") {
      return Promise.resolve();
    }
    return new Promise(function (resolve) {
      var timer = setTimeout(resolve, CHUNK_TIMEOUT);
      function finished() {
        clearTimeout(timer);
        resolve();
      }
      odr.chunks.load(chunk).then(finished, finished);
    });
  }

  /// The next node @p walk visits, a chunk that has not loaded loaded first
  /// and walked into. A chunk that does not load is passed over.
  function step(walk, forward) {
    var node = forward ? walk.nextNode() : walk.previousNode();
    if (node === null || !pending(node)) {
      return Promise.resolve(node);
    }
    return loadChunk(node).then(function () {
      walk.currentNode = node;
      if (!forward && !pending(node)) {
        // into it from its end
        var inner = blocks.walker(node, options);
        var last = null;
        for (
          var each = inner.nextNode();
          each !== null;
          each = inner.nextNode()
        ) {
          last = each;
        }
        if (last !== null) {
          walk.currentNode = last;
          return last;
        }
      }
      return step(walk, forward);
    });
  }

  /// Whether the walk over @p root visits @p node.
  function readable(root, node) {
    if (!root.contains(node)) {
      return false;
    }
    for (
      var element = node.parentElement;
      element !== null && element !== root;
      element = element.parentElement
    ) {
      if (blocks.hidden(element) || reject(element)) {
        return false;
      }
    }
    return true;
  }

  function visited(node) {
    return node.nodeType === Node.TEXT_NODE
      ? node.nodeValue.length > 0
      : atom(node) !== null;
  }

  /// The block @p first begins, @p walk standing on it: the nodes after it
  /// that flow in the same box.
  function blockFrom(walk, first) {
    var owner = blocks.blockOf(first);
    var block = {
      owners: [owner],
      text: "",
      pieces: [],
      first: first,
      last: first,
    };
    function add(node) {
      var text = blocks.textOf(node, options);
      block.pieces.push({
        node: node,
        begin: block.text.length,
        end: block.text.length + text.length,
      });
      block.text += text;
      block.last = node;
    }
    add(first);
    function more() {
      return step(walk, true).then(function (node) {
        if (node === null || blocks.blockOf(node) !== owner) {
          return block;
        }
        add(node);
        return more();
      });
    }
    return more();
  }

  /// The first block with words after @p after, a node in @p root, or from
  /// the start of @p root where it is null.
  function blockAfter(root, after) {
    var walk = blocks.walker(root, options);
    if (after !== null) {
      walk.currentNode = after;
    }
    return step(walk, true).then(function (node) {
      if (node === null) {
        return null;
      }
      return blockFrom(walk, node).then(function (block) {
        return block.text.trim() === "" ? blockAfter(root, block.last) : block;
      });
    });
  }

  /// The block @p node is in, from its start, or the first after it; one
  /// without words passed over unless @p empty.
  function blockAt(root, node, empty) {
    var walk = blocks.walker(root, options);
    walk.currentNode = node;
    // a chunk that has not loaded is walked into once it has
    var found =
      visited(node) && !pending(node)
        ? Promise.resolve(node)
        : (pending(node) ? loadChunk(node) : Promise.resolve()).then(
            function () {
              walk.currentNode = node;
              return step(walk, true);
            },
          );
    return found.then(function (first) {
      if (first === null) {
        return null;
      }
      var owner = blocks.blockOf(first);
      walk.currentNode = first;
      for (
        var back = walk.previousNode();
        back !== null && !pending(back) && blocks.blockOf(back) === owner;
        back = walk.previousNode()
      ) {
        first = back;
      }
      walk.currentNode = first;
      return blockFrom(walk, first).then(function (block) {
        return block.text.trim() === "" && !empty
          ? blockAfter(root, block.last)
          : block;
      });
    });
  }

  /// The block with words before the one @p first begins.
  function blockBefore(root, first) {
    var walk = blocks.walker(root, options);
    walk.currentNode = first;
    function back() {
      return step(walk, false).then(function (node) {
        if (node === null) {
          return null;
        }
        return blockAt(root, node, true).then(function (block) {
          if (block === null || block.text.trim() !== "") {
            return block;
          }
          walk.currentNode = block.first;
          return back();
        });
      });
    }
    return back();
  }

  /// A line of a pdf or of a plain-text file is no paragraph: the lines
  /// that follow on in the same box are read with it, up to the end of a
  /// sentence.
  function lineOf(owner) {
    var parent = owner === null ? null : owner.parentElement;
    return (
      parent !== null &&
      (parent.classList.contains("sel") ||
        parent.classList.contains("odr-text-lines"))
    );
  }

  function grow(root, block) {
    if (block === null || !lineOf(block.owners[0])) {
      return Promise.resolve(block);
    }
    function more() {
      if (SENTENCE_END.test(block.text) || block.text.length >= LIMIT) {
        return block;
      }
      return blockAfter(root, block.last).then(function (next) {
        var line = block.owners[block.owners.length - 1];
        if (next === null || next.owners[0] !== line.nextElementSibling) {
          return block;
        }
        if (!/[-\s]$/.test(block.text)) {
          block.pieces.push({
            node: null,
            begin: block.text.length,
            end: block.text.length + 1,
          });
          block.text += " ";
        }
        var base = block.text.length;
        next.pieces.forEach(function (piece) {
          block.pieces.push({
            node: piece.node,
            begin: base + piece.begin,
            end: base + piece.end,
          });
        });
        block.text += next.text;
        block.owners.push(next.owners[0]);
        block.last = next.last;
        return more();
      });
    }
    return more();
  }

  /// Where a part of @p text from @p from ends: all of it where it fits,
  /// else the end of the last sentence that does, else of the last word.
  function partEnd(text, from) {
    if (text.length - from <= LIMIT) {
      return text.length;
    }
    var window_ = text.slice(from, from + LIMIT);
    var cut = 0;
    if (typeof Intl !== "undefined" && typeof Intl.Segmenter === "function") {
      var segments = new Intl.Segmenter(undefined, {
        granularity: "sentence",
      }).segment(window_);
      for (var each of segments) {
        if (each.index > 0) {
          cut = each.index;
        }
      }
    } else {
      var sentence = /[.!?…。！？]["'”’»)\]]*\s+/g;
      for (
        var match = sentence.exec(window_);
        match !== null;
        match = sentence.exec(window_)
      ) {
        if (match.index + match[0].length < window_.length) {
          cut = match.index + match[0].length;
        }
      }
    }
    if (cut === 0) {
      cut = window_.lastIndexOf(" ") + 1;
    }
    if (cut === 0) {
      cut = LIMIT;
      var unit = text.charCodeAt(from + cut - 1);
      if (unit >= 0xd800 && unit <= 0xdbff) {
        --cut;
      }
    }
    return from + cut;
  }

  var counter = 0;

  /// An utterance: the part of @p block from @p from, each piece of its
  /// text with the node it came from and where in that node it starts.
  function part(block, from) {
    var to = partEnd(block.text, from);
    var pieces = [];
    block.pieces.forEach(function (piece) {
      if (piece.end <= from || piece.begin >= to) {
        return;
      }
      pieces.push({
        node: piece.node,
        begin: Math.max(piece.begin, from) - from,
        end: Math.min(piece.end, to) - from,
        offset: Math.max(from - piece.begin, 0),
      });
    });
    return {
      id: "r" + ++counter,
      text: block.text.slice(from, to),
      pieces: pieces,
      block: block,
      from: from,
      to: to,
      word: null,
      stale: false,
    };
  }

  /// The last node of the box @p block ends in, which a search's marks or an
  /// edit may have split further since.
  function tailOf(root, block) {
    var last = block.last;
    var owner = blocks.blockOf(last);
    var walk = blocks.walker(root, options);
    walk.currentNode = last;
    for (var next = walk.nextNode(); next !== null; next = walk.nextNode()) {
      if (pending(next) || blocks.blockOf(next) !== owner) {
        break;
      }
      last = next;
    }
    return last;
  }

  /// Where the walk goes on after @p block. Undefined where an edit took
  /// away all of it, so there is nothing to go on from.
  function resume(root, block) {
    if (block.last.isConnected && root.contains(block.last)) {
      return tailOf(root, block);
    }
    var owner = block.owners[block.owners.length - 1];
    return owner !== null && owner.isConnected && root.contains(owner)
      ? lastDescendant(owner)
      : undefined;
  }

  /// The utterance after @p utterance, null at the end.
  function after(root, utterance) {
    var block = utterance.block;
    if (block.text.slice(utterance.to).trim() !== "") {
      return Promise.resolve(part(block, utterance.to));
    }
    var from = resume(root, block);
    if (from === undefined) {
      return Promise.resolve(null);
    }
    return blockAfter(root, from)
      .then(function (next) {
        return grow(root, next);
      })
      .then(function (next) {
        return next === null ? null : part(next, 0);
      });
  }

  // - where it is shown -

  /// Where the pages a paginated view projects show a point of its source,
  /// null where they do not yet.
  function shown(node, offset) {
    var view = odr.documentView;
    if (view === undefined || !view.active() || !view.source.contains(node)) {
      return [node, offset];
    }
    var point = view.sourcePoint(node, offset);
    return point === null ? null : view.viewPoint(point);
  }

  function edge(piece, at) {
    var node = piece.node;
    if (node.nodeType === Node.TEXT_NODE) {
      return shown(node, piece.offset + at - piece.begin);
    }
    var parent = node.parentNode;
    var index = Array.prototype.indexOf.call(parent.childNodes, node);
    return shown(parent, at > piece.begin ? index + 1 : index);
  }

  /// The DOM ranges `[begin, end)` of @p utterance covers, as shown: one
  /// for each node it came from, so what lies between, a list's marker or
  /// the space between two lines, is not painted.
  function rangesOf(utterance, begin, end) {
    var ranges = [];
    utterance.pieces.forEach(function (piece) {
      if (
        piece.node === null ||
        !piece.node.isConnected ||
        piece.end <= begin ||
        piece.begin >= end
      ) {
        return;
      }
      var start = edge(piece, Math.max(begin, piece.begin));
      var stop = edge(piece, Math.min(end, piece.end));
      if (start === null || stop === null) {
        return;
      }
      var range = document.createRange();
      try {
        range.setStart(start[0], start[1]);
        range.setEnd(stop[0], stop[1]);
      } catch (error) {
        // an edit took the offset away
        return;
      }
      ranges.push(range);
    });
    return ranges;
  }

  function cellOf(utterance) {
    var owner = utterance.block.owners[0];
    return owner !== null && owner.closest(".odr-sheet") !== null
      ? owner.closest("td")
      : null;
  }

  var tints =
    typeof CSS !== "undefined" &&
    CSS.highlights !== undefined &&
    typeof Highlight === "function";
  var layer = null;
  var boxes = [];
  var frame = 0;

  var styled = false;

  function ensureStyle() {
    if (styled) {
      return;
    }
    styled = true;
    var style = document.createElement("style");
    style.textContent =
      "::highlight(odr-read-block){background-color:rgba(255,213,0,.25)}" +
      "::highlight(odr-read-word){background-color:rgba(255,170,0,.55)}" +
      ".odr-read-box{position:absolute;left:0;top:0;box-sizing:border-box;border-radius:2px}";
    document.head.appendChild(style);
  }

  function ensureLayer() {
    if (layer !== null) {
      return;
    }
    // past `<body>`, the editable root, and fixed, so a scroll only moves
    // what is placed in it
    layer = document.createElement("div");
    layer.className = "odr-read-layer";
    layer.setAttribute("aria-hidden", "true");
    layer.style.cssText =
      "position:fixed;inset:0;pointer-events:none;overflow:hidden;z-index:2147483645";
    document.documentElement.appendChild(layer);
  }

  /// Boxes over @p rects: a sheet's cell, outlined as a selection is, and
  /// the block where the browser paints no highlight.
  function place(rects) {
    var used = 0;
    rects.forEach(function (given) {
      var rect = given.rect;
      if (rect.width === 0 && rect.height === 0) {
        return;
      }
      var box = boxes[used];
      if (box === undefined) {
        box = document.createElement("div");
        box.className = "odr-read-box";
        layer.appendChild(box);
        boxes.push(box);
      }
      box.style.border = given.outline ? "2px solid rgb(255,170,0)" : "none";
      // important, as `document-dark.css` clears the background of every `div`
      box.style.setProperty(
        "background",
        given.outline ? "none" : "rgba(255,213,0,.25)",
        "important",
      );
      box.style.width = rect.width + "px";
      box.style.height = rect.height + "px";
      box.style.transform = "translate(" + rect.left + "px," + rect.top + "px)";
      box.style.display = "";
      ++used;
    });
    for (var i = used; i < boxes.length; ++i) {
      boxes[i].style.display = "none";
    }
  }

  function paint(name, ranges) {
    if (ranges.length === 0) {
      CSS.highlights.delete(name);
      return;
    }
    var highlight = new Highlight();
    ranges.forEach(function (range) {
      highlight.add(range);
    });
    CSS.highlights.set(name, highlight);
  }

  function draw() {
    frame = 0;
    ensureStyle();
    var utterance = state === null ? null : state.current;
    var block =
      utterance === null ? [] : rangesOf(utterance, 0, utterance.text.length);
    var word =
      utterance === null || utterance.stale || utterance.word === null
        ? []
        : rangesOf(utterance, utterance.word[0], utterance.word[1]);
    if (tints) {
      paint("odr-read-block", block);
      paint("odr-read-word", word);
    }
    var rects = [];
    var cell = utterance === null ? null : cellOf(utterance);
    if (cell !== null) {
      rects.push({ rect: cell.getBoundingClientRect(), outline: true });
    }
    if (!tints) {
      block.forEach(function (range) {
        Array.prototype.forEach.call(range.getClientRects(), function (rect) {
          rects.push({ rect: rect, outline: false });
        });
      });
    }
    if (rects.length > 0 || layer !== null) {
      ensureLayer();
      place(rects);
    }
  }

  function schedule() {
    if (frame === 0) {
      frame = requestAnimationFrame(draw);
    }
  }

  function clear() {
    if (frame !== 0) {
      cancelAnimationFrame(frame);
    }
    frame = 0;
    if (tints) {
      CSS.highlights.delete("odr-read-block");
      CSS.highlights.delete("odr-read-word");
    }
    if (layer !== null) {
      place([]);
    }
  }

  var scrolledAt = -Infinity;
  function scrolled() {
    scrolledAt = Date.now();
  }
  window.addEventListener("wheel", scrolled, { capture: true, passive: true });
  window.addEventListener("touchmove", scrolled, {
    capture: true,
    passive: true,
  });
  window.addEventListener(
    "keydown",
    function (event) {
      // in text being edited, a key moves the caret, not the view
      var target = event.target;
      var editing =
        target !== null &&
        target.nodeType === Node.ELEMENT_NODE &&
        (target.isContentEditable ||
          /^(INPUT|TEXTAREA|SELECT)$/.test(target.nodeName));
      if (
        !editing &&
        /^(Page(Up|Down)|Home|End|Arrow(Up|Down)| )$/.test(event.key)
      ) {
        scrolled();
      }
    },
    true,
  );

  function inView(range) {
    var rects = range.getClientRects();
    if (rects.length === 0) {
      return false;
    }
    var rect = rects[0];
    return (
      (rect.width > 0 || rect.height > 0) &&
      rect.top >= 0 &&
      rect.bottom <= window.innerHeight &&
      rect.left >= 0 &&
      rect.right <= window.innerWidth
    );
  }

  /// Brings the first of @p ranges into view, turning to its page, unless
  /// the reader scrolled away a moment ago. One in view stays where it is.
  function follow(ranges) {
    var range = ranges.length === 0 ? null : ranges[0];
    if (range === null || Date.now() - scrolledAt < SCROLLED_AWAY) {
      return;
    }
    if (inView(range)) {
      return;
    }
    var node = range.startContainer;
    var element =
      node.nodeType === Node.ELEMENT_NODE
        ? node.childNodes[range.startOffset] || node
        : node;
    if (element.nodeType !== Node.ELEMENT_NODE) {
      element = element.parentElement;
    }
    if (element === null) {
      return;
    }
    // a page a single-page layout hides, or a chunk not laid out
    if (odr.chunks !== undefined && typeof odr.chunks.show === "function") {
      odr.chunks.show(element);
    }
    if (!inView(range)) {
      element.scrollIntoView({ block: "center", inline: "nearest" });
    }
  }

  window.addEventListener(
    "scroll",
    function () {
      if (boxes.length > 0) {
        schedule();
      }
    },
    { capture: true, passive: true },
  );
  // the text moved under the highlight
  function moved() {
    if (state !== null) {
      schedule();
    }
  }
  window.addEventListener("resize", moved);
  document.addEventListener("odr-pagination-change", moved);
  document.addEventListener("odr-page-change", moved);

  // - the reading -

  /// While reading: `root`, what is read; `current`, the utterance the host
  /// speaks; `next`, the one sent after it, null at the end and undefined
  /// while it is worked out; `held`, the first of the next slide, which waits
  /// for `next()`; `history`, what was read, for `previous()`.
  var state = null;
  var generation = 0;

  function send(detail) {
    if (typeof odr.onReadAloud === "function") {
      odr.onReadAloud(detail);
    }
  }

  function langOf(utterance) {
    var owner = utterance.block.owners[0];
    var marked = owner === null ? null : owner.closest("[lang]");
    var lang = marked !== null ? marked.lang : document.documentElement.lang;
    return lang || null;
  }

  function message(utterance, flush) {
    var detail = {
      id: utterance.id,
      text: utterance.text,
      lang: langOf(utterance),
    };
    if (flush) {
      detail.flush = true;
    }
    return detail;
  }

  /// An edit inside what is read takes its word highlight: the offsets the
  /// host reports count into the text as it was.
  function edited(records) {
    if (state === null) {
      return;
    }
    [state.current, state.next].forEach(function (utterance) {
      if (!utterance) {
        return;
      }
      for (var i = 0; i < records.length; ++i) {
        var target = records[i].target;
        if (
          utterance.block.owners.some(function (owner) {
            return (
              owner !== null && (owner === target || owner.contains(target))
            );
          })
        ) {
          utterance.stale = true;
          utterance.word = null;
          schedule();
          return;
        }
      }
    });
  }

  function breaksSlide(from, to) {
    return (
      !state.continuous &&
      slideOf(to.block.owners[0]) !== null &&
      slideOf(to.block.owners[0]) !== slideOf(from.block.owners[0])
    );
  }

  /// Works out what follows the current utterance and sends it, so the
  /// host has it queued before the current one ends.
  function prefetch() {
    var token = generation;
    var from = state.current;
    state.next = undefined;
    after(state.root, from).then(function (next) {
      if (token !== generation || state === null || state.current !== from) {
        return;
      }
      if (next !== null && breaksSlide(from, next)) {
        state.held = next;
        next = null;
      }
      state.next = next;
      if (next !== null) {
        send(message(next, false));
      }
      if (state.waiting) {
        advance();
      }
    });
  }

  /// The host speaks @p utterance now; @p flush, in place of what it has
  /// queued.
  function speak(utterance, flush) {
    ++generation;
    state.current = utterance;
    state.next = undefined;
    state.held = null;
    state.waiting = false;
    send(message(utterance, flush));
    show();
    prefetch();
  }

  function show() {
    schedule();
    var utterance = state.current;
    follow(rangesOf(utterance, 0, Math.min(utterance.text.length, 1)));
  }

  /// The current utterance is done: the next one, sent already, is spoken.
  function advance() {
    if (state.next === undefined) {
      state.waiting = true;
      return;
    }
    state.waiting = false;
    state.history.push(state.current);
    var next = state.next;
    if (next !== null) {
      state.current = next;
      state.next = undefined;
      show();
      prefetch();
      return;
    }
    if (state.held !== null) {
      // the slide is read: the next waits for `next()`
      var held = state.held;
      state.current = null;
      state.next = undefined;
      clear();
      send(null);
      state.held = held;
      return;
    }
    finish();
  }

  function finish() {
    end();
    send(null);
  }

  function end() {
    ++generation;
    if (state !== null) {
      state.observer.disconnect();
    }
    state = null;
    clear();
  }

  /// The node reading from the selection starts at: a sheet's pinned cell,
  /// or where the selection starts, in the source of a paginated view.
  function selected(root) {
    if (odr.sheet !== undefined && odr.sheet !== null) {
      var pin = sheetShown().pinned();
      var cell = pin === null ? null : pin.cell;
      if (cell !== null && blocks.hidden(cell)) {
        // a header, which is not read: a row's starts at its row, a column's
        // from the view
        cell = cell.classList.contains("odr-sheet-row-header")
          ? cell.parentElement
          : null;
      }
      return cell !== null && root.contains(cell) ? cell : null;
    }
    var selection = window.getSelection();
    if (selection === null || selection.rangeCount === 0) {
      return null;
    }
    var range = selection.getRangeAt(0);
    return inSource(root, range.startContainer, range.startOffset);
  }

  function inSource(root, node, offset) {
    var view = odr.documentView;
    if (view !== undefined && view.active() && !view.source.contains(node)) {
      var point = view.sourceBoundary(view.sourcePoint(node, offset));
      if (point === null) {
        return null;
      }
      node = point[0];
      offset = point[1];
    }
    if (
      node.nodeType === Node.ELEMENT_NODE &&
      offset < node.childNodes.length
    ) {
      node = node.childNodes[offset];
    }
    return readable(root, node) ? node : null;
  }

  /// What of the window shows content. A sheet's headers stick over its cells,
  /// and only a sheet is read from the column scrolled to.
  function viewport(root) {
    var corner = root.querySelector(":scope>.odr-sheet-head .odr-sheet-corner");
    if (corner === null) {
      return {
        top: 0,
        left: -Infinity,
        bottom: window.innerHeight,
        right: Infinity,
      };
    }
    var rect = corner.getBoundingClientRect();
    return {
      top: Math.max(0, rect.bottom),
      left: Math.max(0, rect.right),
      bottom: window.innerHeight,
      right: window.innerWidth,
    };
  }

  /// The lines of @p text that are not above the view, by their middle.
  function linesFrom(text, port) {
    var range = document.createRange();
    range.selectNodeContents(text);
    return Array.prototype.filter.call(range.getClientRects(), function (rect) {
      return rect.width > 0 && (rect.top + rect.bottom) / 2 > port.top;
    });
  }

  function shows(rect, port) {
    return (
      rect.top < port.bottom && rect.right > port.left && rect.left < port.right
    );
  }

  /// The first text in reading order that shows, or a chunk in view that has
  /// not loaded; else the page shown, else the first text after the view.
  function firstInView(root) {
    var view = odr.documentView;
    var paginated = view !== undefined && view.active() && view.source === root;
    var port = viewport(root);
    var following = null;
    var walk = blocks.walker(paginated ? document.body : root, {
      reject: function (element) {
        if (reject(element)) {
          return true;
        }
        // asking for the text of a chunk out of view would lay it out
        if (!element.matches(".odr-chunk, .odr-pagination-chunk")) {
          return false;
        }
        var rect = element.getBoundingClientRect();
        if (rect.top >= port.bottom && following === null) {
          following = inSource(root, element, 0);
        }
        return rect.bottom <= port.top || rect.top >= port.bottom;
      },
      atom: atom,
    });
    for (var node = walk.nextNode(); node !== null; node = walk.nextNode()) {
      var text = node.nodeType === Node.TEXT_NODE;
      if (text ? node.nodeValue.trim() === "" : !pending(node)) {
        continue;
      }
      var lines = text ? linesFrom(node, port) : [];
      var found = text && lines.length === 0 ? null : inSource(root, node, 0);
      if (found === null) {
        continue;
      }
      if (
        !text ||
        lines.some(function (rect) {
          return shows(rect, port);
        })
      ) {
        return found;
      }
      following = following || found;
    }
    var page = document.querySelector(".odr-page-current");
    return page !== null && root.contains(page) ? page : following;
  }

  odr.readAloud = {
    /// Reads from @p from: `"selection"`, `"view"` or `"start"`. A
    /// selection falls back to the view. Of @p options, `continuous` reads
    /// on past the end of a slide rather than waiting for `next()`.
    start: function (from, options) {
      end();
      var root = rootOf();
      state = {
        root: root,
        continuous: !!(options && options.continuous),
        current: null,
        next: undefined,
        held: null,
        waiting: false,
        history: [],
        observer: new MutationObserver(edited),
      };
      state.observer.observe(root, {
        subtree: true,
        childList: true,
        characterData: true,
      });
      var token = ++generation;
      var node =
        from === "start"
          ? null
          : (from === "selection" ? selected(root) : null) || firstInView(root);
      var found = node === null ? blockAfter(root, null) : blockAt(root, node);
      found
        .then(function (block) {
          return grow(root, block);
        })
        .then(function (block) {
          if (token !== generation) {
            return;
          }
          if (block === null) {
            finish();
            return;
          }
          speak(part(block, 0), true);
        });
      return true;
    },

    /// Skips to the next utterance, or to the next slide where one waits.
    next: function () {
      if (state === null) {
        return false;
      }
      if (state.current === null && state.held !== null) {
        speak(state.held, true);
        return true;
      }
      if (state.current === null) {
        // still finding where to start
        return false;
      }
      if (state.next) {
        state.history.push(state.current);
        speak(state.next, true);
        return true;
      }
      var token = ++generation;
      var from = state.current;
      after(state.root, from).then(function (next) {
        if (token !== generation || state === null) {
          return;
        }
        if (next === null) {
          finish();
          return;
        }
        state.history.push(from);
        speak(next, true);
      });
      return true;
    },

    /// Goes back an utterance, before where reading started too.
    previous: function () {
      if (state === null) {
        return false;
      }
      var token = ++generation;
      var root = state.root;
      var back = state.history.pop();
      if (back !== undefined) {
        // as the block reads now, an edit since included
        var first = back.block.first;
        (first.isConnected && root.contains(first)
          ? blockAt(root, first)
          : Promise.resolve(null)
        )
          .then(function (block) {
            return grow(root, block);
          })
          .then(function (block) {
            if (token !== generation || state === null) {
              return;
            }
            if (block === null) {
              speak(part(back.block, back.from), true);
              return;
            }
            // what is left of the block from there, else all of it
            var from =
              block.text.slice(back.from).trim() === "" ? 0 : back.from;
            speak(part(block, from), true);
          });
        return true;
      }
      var at = state.current || state.held;
      if (at === null) {
        return false;
      }
      blockBefore(root, at.block.first)
        .then(function (block) {
          return grow(root, block);
        })
        .then(function (block) {
          if (token !== generation || state === null) {
            return;
          }
          speak(
            block === null ? part(at.block, at.from) : part(block, 0),
            true,
          );
        });
      return true;
    },

    stop: function () {
      end();
    },

    /// The host: the voice is at `[begin, end)` of utterance @p id, in
    /// UTF-16 units of its text.
    progress: function (id, begin, end) {
      if (state === null) {
        return false;
      }
      if (
        state.current !== null &&
        state.current.id !== id &&
        state.next &&
        state.next.id === id
      ) {
        // the host moved on before it said the last one was done
        advance();
      }
      var utterance = state.current;
      if (utterance === null || utterance.id !== id || utterance.stale) {
        return false;
      }
      utterance.word = [begin, end];
      schedule();
      follow(rangesOf(utterance, begin, end));
      return true;
    },

    /// The host: utterance @p id was spoken to its end.
    done: function (id) {
      if (state === null || state.current === null || state.current.id !== id) {
        return false;
      }
      advance();
      return true;
    },

    /// The utterance spoken, `{id, text}`, or null.
    current: function () {
      return state === null || state.current === null
        ? null
        : { id: state.current.id, text: state.current.text };
    },
  };
})();
