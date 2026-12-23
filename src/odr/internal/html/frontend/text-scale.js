// The text of a text document larger or smaller, its lines wrapped anew; see
// `docs/design/pagination.md`.
(function () {
  "use strict";
  var odr = (window.odr = window.odr || {});
  var root = document.querySelector("[data-odr-pagination]");
  var source = root && root.querySelector(".odr-pagination-original");
  if (!source) return;

  var minScale = 0.5;
  var maxScale = 4;
  var scale = 1;
  var observer = null;
  function clamp(value) {
    return Math.min(maxScale, Math.max(minScale, value));
  }
  var absolute = /^-?[\d.]+(?:pt|px|pc|in|cm|mm|q)$/i;

  // Core writes the sizes of the text inline, in pt. Text fitted to a shape
  // keeps its size.
  function restyle(element) {
    if (element instanceof SVGElement) return;
    ["font-size", "line-height"].forEach(function (property) {
      var value = element.style.getPropertyValue(property);
      if (absolute.test(value))
        element.style.setProperty(
          property,
          "calc(" + value + " * var(--odr-text-scale, 1))",
          element.style.getPropertyPriority(property),
        );
    });
  }
  function restyleAll(node) {
    if (node.nodeType === 1 && node.hasAttribute("style")) restyle(node);
    node.querySelectorAll("[style]").forEach(restyle);
    node.querySelectorAll("template").forEach(function (template) {
      restyleAll(template.content);
    });
  }
  // From the first scale other than 1 on, so a view never scaled is left as
  // core wrote it; what an edit, an undo or a participant puts in follows.
  // The pages are clones of the source and the templates.
  function watch() {
    if (observer !== null) return;
    restyleAll(root);
    observer = new MutationObserver(function (records) {
      records.forEach(function (record) {
        if (record.type === "attributes") restyle(record.target);
        else
          record.addedNodes.forEach(function (node) {
            if (node.nodeType === 1) restyleAll(node);
          });
      });
    });
    observer.observe(source, {
      subtree: true,
      childList: true,
      attributes: true,
      attributeFilter: ["style"],
    });
  }

  // Keeps the text at the top of the viewport there, in a flow.
  function keepPlace() {
    var x = window.innerWidth / 2,
      y = Math.min(80, window.innerHeight / 4);
    var range = null;
    if (document.caretPositionFromPoint) {
      var caret = document.caretPositionFromPoint(x, y);
      if (caret) {
        range = document.createRange();
        range.setStart(caret.offsetNode, caret.offset);
      }
    } else if (document.caretRangeFromPoint) {
      range = document.caretRangeFromPoint(x, y);
    }
    var before = range && odr.getViewportRect(range).top;
    return function () {
      if (!range || !range.startContainer.isConnected) return;
      window.scrollBy(0, odr.getViewportRect(range).top - before);
    };
  }

  // `HtmlConfig::text_scale`, before the first layout
  var opening = parseFloat(root.style.getPropertyValue("--odr-text-scale"));
  if (isFinite(opening) && opening !== 1) {
    scale = clamp(opening);
    root.style.setProperty("--odr-text-scale", String(scale));
    watch();
  }

  odr.getTextScale = function () {
    return scale;
  };

  // 1 is the size the document states.
  odr.setTextScale = function (value) {
    var next = clamp(Number(value));
    if (value === null || !isFinite(next) || next === scale) return scale;
    watch();
    scale = next;
    function apply() {
      root.style.setProperty("--odr-text-scale", String(next));
    }
    var pagination = odr.pagination;
    if (pagination && pagination.getState().active) {
      pagination.restyle(apply);
    } else {
      var restore = keepPlace();
      apply();
      restore();
    }
    if (typeof odr.onTextScaleChange === "function") {
      odr.onTextScaleChange(scale);
    }
    return scale;
  };
})();
