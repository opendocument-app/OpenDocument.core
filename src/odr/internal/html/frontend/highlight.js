// `odr.highlight`: marks drawn over the page that the editor never sees, a
// tint of ranges and a caret with a label. See `docs/design/presence.md`
// decision 6.
(function () {
  "use strict";

  var odr = (window.odr = window.odr || {});

  // past `<body>`, which is the editable root, and fixed, so a scroll in any
  // container only moves what it places
  var layer = null;
  var rules = null;
  var marks = new Map();
  var frame = 0;

  var GLIDE = "transform 80ms linear";
  var LABEL_SHOWN = 3000;

  var tints = typeof CSS !== "undefined" && CSS.highlights !== undefined;

  function ensureLayer() {
    if (layer !== null) {
      return;
    }
    layer = document.createElement("div");
    layer.className = "odr-highlight-layer";
    layer.setAttribute("aria-hidden", "true");
    layer.style.cssText =
      "position:fixed;inset:0;pointer-events:none;overflow:hidden;z-index:2147483646";
    document.documentElement.appendChild(layer);
    rules = document.createElement("style");
    document.head.appendChild(rules);
  }

  function tintRules() {
    var text = "";
    marks.forEach(function (mark, key) {
      text +=
        "::highlight(odr-" + key + "){background-color:color-mix(in srgb," +
        mark.color + " 28%,transparent)}";
    });
    rules.textContent = text;
  }

  function reducedMotion() {
    return (
      typeof window.matchMedia === "function" &&
      window.matchMedia("(prefers-reduced-motion: reduce)").matches
    );
  }

  /// The line box @p caret, a collapsed range, sits on; null where it shows
  /// nothing, as in an element without text.
  function rectOf(caret) {
    var rects = caret.getClientRects();
    if (rects.length > 0) {
      return rects[rects.length - 1];
    }
    var node = caret.startContainer;
    var element = node.nodeType === 1 ? node : node.parentElement;
    if (element === null || !element.isConnected) {
      return null;
    }
    var box = element.getBoundingClientRect();
    return box.height === 0 ? null : box;
  }

  function tint(key, ranges) {
    if (!tints) {
      return;
    }
    var highlight = new Highlight();
    ranges.forEach(function (range) {
      highlight.add(range);
    });
    CSS.highlights.set("odr-" + key, highlight);
  }

  /// Outlines @p boxes in @p mark's color, each an element or `{rect, fill,
  /// dashed}` with `rect` a function answering where it is on screen, null
  /// for nowhere; `fill` tints it. Answers the first that shows, or null.
  function outline(mark, boxes) {
    var first = null;
    var used = 0;
    boxes.forEach(function (given) {
      var element = given.nodeType === 1;
      var rect = element ? given.getBoundingClientRect() : given.rect();
      if (rect === null || (rect.width === 0 && rect.height === 0)) {
        return;
      }
      first = first || rect;
      var box = mark.boxes[used];
      if (box === undefined) {
        box = document.createElement("div");
        box.className = "odr-highlight-box";
        box.style.cssText = "position:absolute;left:0;top:0;box-sizing:border-box";
        layer.appendChild(box);
        mark.boxes.push(box);
      }
      box.style.border =
        !element && given.fill ? "none" : "2px " + (given.dashed ? "dashed " : "solid ") + mark.color;
      box.style.background =
        !element && given.fill ? "color-mix(in srgb," + mark.color + " 18%,transparent)" : "none";
      box.style.width = rect.width + "px";
      box.style.height = rect.height + "px";
      box.style.transform = "translate(" + rect.left + "px," + rect.top + "px)";
      box.style.display = "";
      ++used;
    });
    for (var i = used; i < mark.boxes.length; ++i) {
      mark.boxes[i].style.display = "none";
    }
    return first;
  }

  /// Draws @p mark as its `resolve` finds it now: the page may have laid
  /// its text out anew since.
  function place(mark, key) {
    var found = mark.resolve() || {};
    tint(key, found.ranges || []);
    var framed = outline(mark, found.boxes || []);
    var caret = found.caret || null;
    var rect = caret === null ? null : rectOf(caret);
    // a frame's label sits on its top edge, where a caret of no height goes
    if (rect === null && framed !== null) {
      rect = { left: framed.left + 1, top: framed.top, height: 0 };
    }
    if (rect === null) {
      mark.element.style.display = "none";
      return;
    }
    var element = mark.element;
    var last = mark.at;
    // along a line it glides, anywhere else it jumps
    var glides =
      last !== null &&
      element.style.display !== "none" &&
      Math.abs(last.top - rect.top) < 1 &&
      Math.abs(last.left - rect.left) < 4 * rect.height &&
      !reducedMotion();
    element.style.transition = glides ? GLIDE : "none";
    element.style.display = "";
    element.style.height = rect.height + "px";
    element.style.transform =
      "translate(" + rect.left + "px," + rect.top + "px)";
    // under the caret where the view leaves no room above it
    var below = rect.top < mark.label.offsetHeight;
    mark.label.style.bottom = below ? "auto" : "100%";
    mark.label.style.top = below ? "100%" : "auto";
    mark.at = { left: rect.left, top: rect.top };
  }

  function draw() {
    frame = 0;
    marks.forEach(place);
  }

  function schedule() {
    if (frame === 0 && marks.size > 0) {
      frame = requestAnimationFrame(draw);
    }
  }

  function showLabel(mark) {
    mark.label.style.opacity = "1";
    clearTimeout(mark.fade);
    mark.fade = setTimeout(function () {
      mark.label.style.opacity = "0";
    }, LABEL_SHOWN);
  }

  function create(key) {
    ensureLayer();
    var element = document.createElement("div");
    element.className = "odr-highlight-caret";
    element.setAttribute("data-odr-highlight", key);
    element.style.cssText =
      "position:absolute;left:0;top:0;width:2px;margin-left:-1px;display:none";
    var label = document.createElement("div");
    label.className = "odr-highlight-label";
    label.style.cssText =
      "position:absolute;left:0;white-space:nowrap;font:12px/1.4 sans-serif;" +
      "color:#fff;padding:0 4px;border-radius:3px 3px 3px 0;transition:opacity 300ms";
    element.appendChild(label);
    layer.appendChild(element);
    return {
      element: element,
      label: label,
      color: null,
      where: null,
      resolve: null,
      boxes: [],
      at: null,
      fade: 0,
    };
  }

  window.addEventListener("scroll", schedule, { capture: true, passive: true });
  window.addEventListener("resize", schedule);
  // the text moved under the marks
  document.addEventListener("odr-pagination-change", schedule);
  // a single-page layout shows another page, with no scroll
  document.addEventListener("odr-page-change", schedule);
  document.addEventListener("odr-chunk-filled", schedule);

  odr.highlight = {
    /// Marks under @p key, a CSS identifier, in @p mark's `color`: what its
    /// `resolve` answers each time the layer draws, `{ranges, caret, boxes}`,
    /// DOM ranges to tint, a collapsed range or null for a caret labelled
    /// with `label`, and boxes to outline (`outline`), the label on the
    /// first where there is no caret. A changed `where` shows the label
    /// again for a while.
    set: function (key, mark) {
      var shown = marks.get(key);
      if (shown === undefined) {
        shown = create(key);
        marks.set(key, shown);
      }
      shown.resolve = mark.resolve;
      if (shown.color !== mark.color) {
        shown.color = mark.color;
        shown.element.style.background = mark.color;
        shown.label.style.background = mark.color;
        tintRules();
      }
      shown.label.textContent = mark.label || "";
      if (shown.where !== mark.where) {
        shown.where = mark.where;
        showLabel(shown);
      }
      schedule();
    },

    remove: function (key) {
      var shown = marks.get(key);
      if (shown === undefined) {
        return;
      }
      clearTimeout(shown.fade);
      shown.element.parentNode.removeChild(shown.element);
      shown.boxes.forEach(function (box) {
        box.parentNode.removeChild(box);
      });
      marks.delete(key);
      if (tints) {
        CSS.highlights.delete("odr-" + key);
      }
      tintRules();
    },

    keys: function () {
      return Array.from(marks.keys());
    },
  };
})();
