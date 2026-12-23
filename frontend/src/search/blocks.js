// `odr.blocks`: the text of the page as the boxes it flows in, which search
// matches within and read-aloud reads one at a time.
(function () {
  "use strict";

  var odr = (window.odr = window.odr || {});

  var inlineTags = {
    A: true,
    ABBR: true,
    AUDIO: true,
    B: true,
    BDI: true,
    BDO: true,
    BIG: true,
    BR: true,
    CITE: true,
    CODE: true,
    DATA: true,
    DEL: true,
    DFN: true,
    EM: true,
    FONT: true,
    I: true,
    IMG: true,
    INS: true,
    KBD: true,
    LABEL: true,
    MARK: true,
    Q: true,
    S: true,
    SAMP: true,
    SMALL: true,
    SPAN: true,
    STRONG: true,
    SUB: true,
    SUP: true,
    TIME: true,
    U: true,
    VAR: true,
    VIDEO: true,
    WBR: true,
  };

  // Whether an element flows inline, from its own style, the one class the
  // frontend css makes a block of, and its tag. Not `getComputedStyle`,
  // which computes the style of a whole chunk the browser does not lay out.
  // An svg element and a custom element other than `x-p` flow inline, as in
  // the browser.
  function isInline(element) {
    var display = element.style.display;
    if (display !== "") {
      return display.indexOf("inline") === 0 || display === "contents";
    }
    if (element.namespaceURI !== "http://www.w3.org/1999/xhtml") {
      return true;
    }
    if (element.classList.contains("odr-sheet-raised-box")) {
      return false;
    }
    var name = element.nodeName;
    return (
      inlineTags[name] === true || (name.indexOf("-") !== -1 && name !== "X-P")
    );
  }

  // The box a node flows in. Text under one reads as a run; text under two
  // does not, and a keyword must not match across the break between them.
  function blockOf(node) {
    var element = node.parentElement;
    while (element !== null && isInline(element)) {
      element = element.parentElement;
    }
    return element;
  }

  // `aria-hidden` keeps a pdf's glyph layer out, which repeats the text of
  // its text layer. The numbers and letters of a sheet label its rows and
  // columns; they are not its content. Nor is text the document hides.
  function hidden(element) {
    var name = element.nodeName;
    return (
      name === "SCRIPT" ||
      name === "STYLE" ||
      element.hidden ||
      element.getAttribute("aria-hidden") === "true" ||
      (name === "TH" &&
        (element.classList.contains("odr-sheet-row-header") ||
          element.classList.contains("odr-sheet-column-header")))
    );
  }

  /// A walker over the text nodes under @p root in document order. Of
  /// @p options, `reject(element)` leaves out a subtree beside what `hidden`
  /// does, and `atom(element)` answers the text an element without text stands
  /// for, null for none, which the walker then visits as it does a text node.
  function walker(root, options) {
    var reject = (options && options.reject) || null;
    var atom = (options && options.atom) || null;
    return document.createTreeWalker(
      root,
      NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT,
      {
        acceptNode: function (node) {
          if (node.nodeType === Node.TEXT_NODE) {
            return node.nodeValue.length > 0
              ? NodeFilter.FILTER_ACCEPT
              : NodeFilter.FILTER_REJECT;
          }
          if (hidden(node) || (reject !== null && reject(node))) {
            return NodeFilter.FILTER_REJECT;
          }
          return atom !== null && atom(node) !== null
            ? NodeFilter.FILTER_ACCEPT
            : NodeFilter.FILTER_SKIP;
        },
      },
    );
  }

  /// The text a node the walker visits stands for.
  function textOf(node, options) {
    return node.nodeType === Node.TEXT_NODE
      ? node.nodeValue
      : options.atom(node);
  }

  /// Every block under @p root: its text, and the piece of it each node the
  /// walker visits contributed, `[begin, end)`. A pdf writes a word per span
  /// and a slide a run per span, so a block of several pieces is the
  /// ordinary case.
  function collect(root, options) {
    var walk = walker(root, options);
    var result = [];
    var block = null;
    var open = null;
    for (var node = walk.nextNode(); node !== null; node = walk.nextNode()) {
      var owner = blockOf(node);
      if (open === null || owner !== block) {
        open = { text: "", pieces: [] };
        block = owner;
        result.push(open);
      }
      var text = textOf(node, options);
      open.pieces.push({
        node: node,
        begin: open.text.length,
        end: open.text.length + text.length,
      });
      open.text += text;
    }
    return result;
  }

  odr.blocks = {
    blockOf: blockOf,
    hidden: hidden,
    walker: walker,
    textOf: textOf,
    collect: collect,
  };
})();
