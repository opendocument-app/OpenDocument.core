(function () {
  "use strict";

  var odr = (window.odr = window.odr || {});
  var SVG = "http://www.w3.org/2000/svg";

  var tool = null;
  var color = [1, 0.9, 0.2];
  var width = 2;
  // never changed in place, since `past` and `undone` hold earlier ones
  var pending = [];
  // what `pending` was before each change, newest last
  var past = [];
  // what `undo` took, newest last; any other change drops it
  var undone = [];
  var nextId = 1;
  // what `setStamp` holds: strokes moved to the origin, and their extent
  var stamp = null;
  // the id of the placed stamp that shows its handles, null for none
  var selected = null;

  function copyArrays(value) {
    return Array.isArray(value) ? value.map(copyArrays) : value;
  }

  function snapshot(value) {
    var copy = {};
    Object.keys(value).forEach(function (key) {
      copy[key] = copyArrays(value[key]);
    });
    return copy;
  }

  /// Gesture policy, the viewer's to set. `inkPointerTypes` null takes any.
  var options = {
    markOnSelection:
      document.body.getAttribute("data-odr-annotation-mark-on-selection") ===
      "true",
    inkPointerTypes: null,
    touchAction: "none",
    overscrollBehavior: "contain",
    /// How wide the eraser reaches, in points.
    eraserWidth: 12,
    /// The width in points a stamp takes where a tap places it.
    stampWidth: 144,
  };

  /// Raised as what is pending changes, as `{count, canUndo, canRedo}`; a
  /// gesture counts once it ends.
  odr.onAnnotationChange = function () {};
  // `{reason, page}`: `lastPage` where `removePage` would leave no page of the
  // document's own, `partialDocument` where a page call would arrange a document
  // of which the view shows only some pages.
  odr.onAnnotationRefused = function (event) {
    console.warn("annotation refused: " + event.reason);
  };

  /// Raised as another tool is armed, or none: `{tool}`, as `getTool` answers.
  odr.onAnnotationToolChange = function () {};

  var reported = pending;

  function changed() {
    if (pending === reported) {
      return;
    }
    reported = pending;
    if (typeof odr.onAnnotationChange === "function") {
      odr.onAnnotationChange({
        count: pending.length,
        canUndo: past.length > 0,
        canRedo: undone.length > 0,
      });
    }
  }

  /// Makes @p next what is pending, as one step of the history.
  function commit(next) {
    past.push(pending);
    pending = next;
    undone = [];
  }

  function add(annotation) {
    commit(pending.concat([annotation]));
  }

  /// Steps through the history, but not under a gesture that is adding to it.
  function step(from, to) {
    if (from.length === 0 || livePointer() !== null) {
      return;
    }
    to.push(pending);
    pending = from.pop();
    redraw();
    changed();
  }

  function pages() {
    return Array.prototype.slice.call(
      document.querySelectorAll("[data-odr-space]"),
    );
  }

  function pageOf(index) {
    var all = pages();
    for (var i = 0; i < all.length; ++i) {
      if (+all[i].getAttribute("data-odr-page") === index) {
        return all[i];
      }
    }
    return null;
  }

  /// The layout size of @p element, read off its style where `single` hides
  /// it.
  function sizeOf(element) {
    if (element.offsetWidth > 0) {
      return [element.offsetWidth, element.offsetHeight];
    }
    var style = getComputedStyle(element);
    return [parseFloat(style.width) || 0, parseFloat(style.height) || 0];
  }

  /// The size of a page's content before any turn.
  function frameSize(page) {
    var frame = frameOf(page);
    if (turnOf(page) !== 0 && frame !== page) {
      return sizeOf(frame);
    }
    var size = sizeOf(page);
    // one that has not loaded has only its box, whose sides a turn swaps
    return turnOf(page) % 2 === 1 ? size.reverse() : size;
  }

  /// Any page that shows, for `layoutScale`.
  function shownPage() {
    return pages().filter(function (page) {
      return page.offsetWidth > 0;
    })[0];
  }

  /// What an event's point is scaled by to reach the space the rects report,
  /// which is the space `toBox` takes. A webkit view leaves the fit's zoom out
  /// of a rect while an event carries it; a chromium one reports both alike.
  /// Read once per event, not per sample: each call costs two layouts.
  function layoutScale(page) {
    if (!page || !odr.getViewportRect) {
      return 1;
    }
    var drawn = odr.getViewportRect(page);
    var raw = page.getBoundingClientRect();
    return drawn && drawn.width && raw.width ? raw.width / drawn.width : 1;
  }

  /// What a page's content and overlays sit in, which `rotatePage` turns.
  function frameOf(page) {
    return page.querySelector(":scope > .pc") || page;
  }

  /// Quarter turns clockwise `rotatePage` gave the page.
  function turnOf(page) {
    return +page.getAttribute("data-odr-turn") || 0;
  }

  /// A layout point to page-box points of the page as shown. The page box is
  /// laid out in inches, so its own layout width in css pixels gives the
  /// scale a zoom transform is applied on top of.
  function toShown(page, x, y) {
    var rect = page.getBoundingClientRect();
    var zoom = page.offsetWidth ? rect.width / page.offsetWidth : 1;
    return [((x - rect.left) / zoom) * 0.75, ((y - rect.top) / zoom) * 0.75];
  }

  /// Page-box points of the page as shown to those of the page as rendered
  /// (y-down, the unit the overlay draws in), undoing a turn made here.
  function unturn(page, p) {
    var size = frameSize(page);
    var w = size[0] * 0.75;
    var h = size[1] * 0.75;
    return [
      [p[0], p[1]],
      [p[1], h - p[0]],
      [w - p[0], h - p[1]],
      [w - p[1], p[0]],
    ][turnOf(page)];
  }

  function toBox(page, x, y) {
    return unturn(page, toShown(page, x, y));
  }

  /// Page-box points to pdf user space, through the page's own inverse.
  function toUserSpace(page, x, y) {
    var m = page.getAttribute("data-odr-space").split(",").map(Number);
    return [m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]];
  }

  /// Two overlays per page: `multiply` for the washes that have to let the
  /// text through, and a normal one for the marks drawn on top of it.
  function overlay(page, multiply) {
    var name = multiply ? "an an-m" : "an";
    var frame = frameOf(page);
    var svg = frame.querySelector(':scope > svg[class="' + name + '"]');
    if (!svg) {
      svg = document.createElementNS(SVG, "svg");
      svg.setAttribute("class", name);
      svg.setAttribute("preserveAspectRatio", "none");
      frame.appendChild(svg);
    }
    var size = frameSize(page);
    svg.setAttribute(
      "viewBox",
      "0 0 " + size[0] * 0.75 + " " + size[1] * 0.75,
    );
    // no content turns it before the page has loaded
    if (frame === page) {
      turnBox(svg, turnOf(page), size[0] + "px", size[1] + "px");
    }
    return svg;
  }

  /// Turns @p element, @p width by @p height, about the corner of its page.
  function turnBox(element, q, width, height) {
    var style = element.style;
    style.width = q === 0 ? "" : width;
    style.height = q === 0 ? "" : height;
    style.transformOrigin = q === 0 ? "" : "0 0";
    style.transform = turnTransform(q, width, height);
  }

  function turnTransform(q, width, height) {
    return [
      "",
      "translateX(" + height + ") rotate(90deg)",
      "translate(" + width + ", " + height + ") rotate(180deg)",
      "translateY(" + width + ") rotate(270deg)",
    ][q];
  }

  function css(c) {
    return (
      "rgb(" +
      c
        .map(function (v) {
          return Math.round(Math.max(0, Math.min(1, v)) * 255);
        })
        .join(",") +
      ")"
    );
  }

  function inkPath(strokes) {
    return strokes
      .map(function (s) {
        var d = "M " + s[0] + " " + s[1];
        for (var i = 2; i < s.length; i += 2) {
          d += " L " + s[i] + " " + s[i + 1];
        }
        return d;
      })
      .join(" ");
  }

  /// `[left, top, right, bottom]` of @p strokes. A signature runs to many
  /// thousand points, too many to spread.
  function extentOf(strokes) {
    var box = [Infinity, Infinity, -Infinity, -Infinity];
    strokes.forEach(function (s) {
      for (var i = 0; i < s.length; i += 2) {
        box[0] = Math.min(box[0], s[i]);
        box[1] = Math.min(box[1], s[i + 1]);
        box[2] = Math.max(box[2], s[i]);
        box[3] = Math.max(box[3], s[i + 1]);
      }
    });
    return box;
  }

  function draw(annotation) {
    var page = pageOf(annotation.page);
    if (!page) {
      return null;
    }
    var svg = overlay(page, annotation.type === "highlight");
    var node = document.createElementNS(SVG, "path");
    if (annotation.type === "ink") {
      node.setAttribute("d", inkPath(annotation.strokes));
      node.setAttribute("fill", "none");
      node.setAttribute("stroke", css(annotation.color));
      node.setAttribute("stroke-width", annotation.width);
      node.setAttribute("stroke-linecap", "round");
      node.setAttribute("stroke-linejoin", "round");
    } else {
      node.setAttribute(
        "d",
        annotation.boxes.map(barPath(annotation.type)).join(" "),
      );
      if (annotation.type === "squiggly") {
        node.setAttribute("fill", "none");
        node.setAttribute("stroke", css(annotation.color));
        node.setAttribute("stroke-width", 1);
      } else {
        node.setAttribute("fill", css(annotation.color));
      }
    }
    node.setAttribute("data-odr-annotation", annotation.id);
    svg.appendChild(node);
    return node;
  }

  /// The shape one covered box gets, in page-box points.
  function barPath(type) {
    return function (b) {
      var h = b[3] - b[1];
      if (type === "highlight") {
        return rect(b[0], b[1], b[2] - b[0], h);
      }
      // `b[3]` is the bottom of the glyph boxes, so an underline and a
      // squiggle hang below it. A strike-out is the one meant to cross.
      if (type === "underline") {
        return rect(b[0], b[3], b[2] - b[0], Math.max(h / 16, 0.5));
      }
      if (type === "strikeOut") {
        return rect(b[0], b[1] + h / 2, b[2] - b[0], Math.max(h / 16, 0.5));
      }
      var step = Math.max(h / 8, 1);
      var d = "M " + b[0] + " " + b[3];
      var up = true;
      for (var x = b[0] + step; x < b[2]; x += step, up = !up) {
        d += " L " + x + " " + (up ? b[3] + step : b[3]);
      }
      return d;
    };
  }

  function rect(x, y, w, h) {
    return "M " + x + " " + y + " h " + w + " v " + h + " h " + -w + " Z";
  }

  /// The marks the file has on @p page that no pending entry erases, each as a
  /// pending one with `saved`, its object.
  function savedMarks(page) {
    var index = +page.getAttribute("data-odr-page");
    return Array.prototype.map
      .call(page.querySelectorAll("[data-odr-mark]"), function (node) {
        var mark = JSON.parse(node.getAttribute("data-odr-mark"));
        mark.page = index;
        mark.saved = node.getAttribute("data-odr-saved");
        mark.id = index + ":" + mark.saved;
        return mark;
      })
      .filter(function (mark) {
        return !isErased(mark.page, mark.saved);
      });
  }

  function isErased(page, saved) {
    return pending.some(function (a) {
      return a.type === "erase" && a.page === page && a.saved === saved;
    });
  }

  /// The entry of `pending` that takes a saved @p mark off the file.
  function erasure(mark) {
    return {
      id: nextId++,
      type: "erase",
      page: mark.page,
      saved: mark.saved,
    };
  }

  function showSaved() {
    // a page that cannot be placed on has no index
    var nodes = document.querySelectorAll("[data-odr-page] [data-odr-mark]");
    nodes.forEach(function (node) {
      var page = node.closest("[data-odr-page]");
      var gone = isErased(
        +page.getAttribute("data-odr-page"),
        node.getAttribute("data-odr-saved"),
      );
      node.style.display = gone ? "none" : "";
    });
  }

  /// Hides the file's own drawing of @p mark for one that can follow a drag.
  function drawInPlace(mark) {
    adjusting.page.querySelector(
      '[data-odr-saved="' + mark.saved + '"]',
    ).style.display = "none";
    return draw(mark);
  }

  function redraw() {
    layOut();
    showSaved();
    pages().forEach(function (page) {
      frameOf(page)
        .querySelectorAll(":scope > svg.an")
        .forEach(function (svg) {
          svg.textContent = "";
        });
    });
    pending.filter(isMark).forEach(draw);
    if (placing) {
      draw(placing.annotation);
    }
    if (adjusting && adjusting.strokes !== null && adjusting.mark.saved) {
      drawInPlace(adjusting.mark);
    }
    // a rebuild throws away the node a live stroke draws into
    var live =
      stroke ||
      (placing && placing.annotation) ||
      (adjusting && adjusting.mark);
    strokeNode = live ? nodeOf(live) : null;
    drawHandles();
  }

  function nodeOf(annotation) {
    return document.querySelector(
      '[data-odr-annotation="' + annotation.id + '"]',
    );
  }

  function pushBox(byPage, left, top, right, bottom) {
    if (right - left < 0.5 || bottom - top < 0.5) {
      return;
    }
    var page = pageAt((left + right) / 2, (top + bottom) / 2);
    if (!page) {
      return;
    }
    var index = +page.getAttribute("data-odr-page");
    var a = toBox(page, left, top);
    var b = toBox(page, right, bottom);
    // a turned page swaps the corners
    (byPage[index] = byPage[index] || []).push([
      Math.min(a[0], b[0]),
      Math.min(a[1], b[1]),
      Math.max(a[0], b[0]),
      Math.max(a[1], b[1]),
    ]);
  }

  /// The selection-layer nodes a range touches. The gap spacers count: a word
  /// break is inside what the reader marked, and leaving it out breaks one
  /// mark into a bar per word.
  var RUNS = ".sr,.sg,.sw";

  function selectedRuns(selection, range) {
    var scope = range.commonAncestorContainer;
    if (!scope.querySelectorAll) {
      scope = scope.parentElement;
    }
    if (!scope) {
      return [];
    }
    var self = scope.closest ? scope.closest(RUNS) : null;
    if (self) {
      return [self];
    }
    return Array.prototype.filter.call(
      scope.querySelectorAll(RUNS),
      function (run) {
        return selection.containsNode(run, true);
      },
    );
  }

  /// Every glyph-layer rect on the page, read once per mark. `runBox` walks
  /// this rather than the DOM, which would be a layout per run.
  function glyphRects() {
    var out = [];
    var glyphs = document.querySelectorAll(".g");
    for (var i = 0; i < glyphs.length; ++i) {
      if (glyphs[i].textContent.length === 0) {
        continue;
      }
      var r = glyphs[i].getBoundingClientRect();
      if (r.width >= 0.2 && r.height >= 0.2) {
        out.push(r);
      }
    }
    return out;
  }

  /// @p box grown to the glyphs it stands over. The selection layer states one
  /// em of a substituted font, and a descender falls out of it, so a mark that
  /// takes that box alone cuts the tails off the text it marks.
  function overInk(box, glyphs) {
    var top = box.top;
    var bottom = box.bottom;
    var reach = (box.bottom - box.top) / 2;
    for (var i = 0; i < glyphs.length; ++i) {
      var g = glyphs[i];
      if (g.right <= box.left || g.left >= box.right) {
        continue;
      }
      var middle = (g.top + g.bottom) / 2;
      if (middle < box.top - reach || middle > box.bottom + reach) {
        continue;
      }
      top = Math.min(top, g.top);
      bottom = Math.max(bottom, g.bottom);
    }
    return [top, bottom];
  }

  /// Whether two client boxes touch on one line: lines set tight overlap a
  /// little too.
  function touch(a, b) {
    var shared = Math.min(a.bottom, b.bottom) - Math.max(a.top, b.top);
    return (
      a.left - b.right < 0.6 &&
      b.left - a.right < 0.6 &&
      shared > Math.min(a.bottom - a.top, b.bottom - b.top) / 2
    );
  }

  /// Client boxes of one line that touch become one: a pdf quad is per line,
  /// and two of them meeting leaves a seam in the paint.
  function joined(boxes) {
    var out = [];
    boxes
      .slice()
      .sort(function (a, b) {
        return a.top - b.top || a.left - b.left;
      })
      .forEach(function (b) {
        var line = {
          left: b.left,
          top: b.top,
          right: b.right,
          bottom: b.bottom,
        };
        for (var i = out.length - 1; i >= 0; --i) {
          if (touch(line, out[i])) {
            var met = out.splice(i, 1)[0];
            line.left = Math.min(line.left, met.left);
            line.right = Math.max(line.right, met.right);
            line.top = Math.min(line.top, met.top);
            line.bottom = Math.max(line.bottom, met.bottom);
            // it may reach one passed over
            i = out.length;
          }
        }
        out.push(line);
      });
    return out;
  }

  /// One run's covered box; a partly selected run takes its horizontal edges
  /// from the rects, clamped to the run, and its vertical ones from the ink.
  function runBox(run, rects, selection, glyphs) {
    var box = run.getBoundingClientRect();
    var left = box.left;
    var right = box.right;
    if (!selection.containsNode(run, false)) {
      left = Infinity;
      right = -Infinity;
      for (var i = 0; i < rects.length; ++i) {
        var rect = rects[i];
        if (
          rect.width < 0.5 ||
          rect.bottom <= box.top ||
          rect.top >= box.bottom ||
          rect.right <= box.left ||
          rect.left >= box.right
        ) {
          continue;
        }
        left = Math.min(left, Math.max(rect.left, box.left));
        right = Math.max(right, Math.min(rect.right, box.right));
      }
    }
    if (right - left < 0.5) {
      return null;
    }
    var ink = overInk(box, glyphs);
    return { left: left, top: ink[0], right: right, bottom: ink[1] };
  }

  /// The boxes a selection covers, per page, in page-box points. Horizontally
  /// the run's box, not the range's rect: that rect follows whatever font the
  /// browser substituted for the layer.
  function selectionBoxes() {
    var selection = window.getSelection();
    var byPage = {};
    if (!selection || selection.isCollapsed) {
      return byPage;
    }
    var glyphs = glyphRects();
    var boxes = [];
    for (var r = 0; r < selection.rangeCount; ++r) {
      var range = selection.getRangeAt(r);
      var rects = range.getClientRects();
      var runs = selectedRuns(selection, range);
      for (var i = 0; i < runs.length; ++i) {
        var box = runBox(runs[i], rects, selection, glyphs);
        if (box !== null) {
          boxes.push(box);
        }
      }
      if (runs.length === 0) {
        // no selection layer under it
        for (var k = 0; k < rects.length; ++k) {
          boxes.push(rects[k]);
        }
      }
    }
    joined(boxes).forEach(function (b) {
      pushBox(byPage, b.left, b.top, b.right, b.bottom);
    });
    return byPage;
  }

  function pageAt(x, y) {
    var all = pages();
    for (var i = 0; i < all.length; ++i) {
      var rect = all[i].getBoundingClientRect();
      if (
        x >= rect.left &&
        x <= rect.right &&
        y >= rect.top &&
        y <= rect.bottom
      ) {
        return all[i];
      }
    }
    return null;
  }

  /// One annotation per page the selection covers. `keep` holds the selection,
  /// which the automatic path cannot: the next `selectionchange` re-marks it.
  function markSelection(type, rgb, keep) {
    if (!type || takesPointer(type)) {
      return false;
    }
    var byPage = selectionBoxes();
    var added = false;
    Object.keys(byPage).forEach(function (index) {
      add({
        id: nextId++,
        page: +index,
        type: type,
        boxes: byPage[index],
        color: rgb.slice(),
      });
      added = true;
    });
    if (added) {
      if (!keep) {
        window.getSelection().removeAllRanges();
      }
      redraw();
      changed();
    }
    return added;
  }

  /// Whether @p type works under the pointer rather than on a selection.
  function takesPointer(type) {
    return type === "ink" || type === "stamp" || type === "eraser";
  }

  var MARKS = ["highlight", "underline", "strikeOut", "squiggly"];

  function known(type) {
    if (type && MARKS.indexOf(type) === -1 && !takesPointer(type)) {
      throw new Error("odr.annotation: unknown tool " + type);
    }
  }

  function arm(value) {
    known(value);
    if (value === "stamp" && !stamp) {
      throw new Error("odr.annotation: no stamp is set");
    }
    var before = tool;
    tool = value || null;
    if (tool !== null) {
      select(null);
    }
    var drawing = takesPointer(tool);
    pages().forEach(function (page) {
      page.classList.toggle("an-draw", drawing);
    });
    document.documentElement.classList.toggle("an-drawing", drawing);
    if (tool !== before && typeof odr.onAnnotationToolChange === "function") {
      odr.onAnnotationToolChange({ tool: tool });
    }
  }

  function rgbOf(value) {
    var rgb = value.slice(0, 3).map(Number);
    if (rgb.length < 3 || !rgb.every(isFinite)) {
      throw new Error("odr.annotation: a color is three numbers");
    }
    return rgb;
  }

  function widthOf(value) {
    var points = Number(value);
    if (value === null || !isFinite(points) || points < 0) {
      throw new Error("odr.annotation: a width is a number of points");
    }
    return points;
  }

  function applyStyle(style) {
    if (style && style.color) {
      color = rgbOf(style.color);
    }
    if (style && style.width !== undefined) {
      width = widthOf(style.width);
    }
  }

  /// Marks the selection once and disarms, if there is anything to mark.
  function markOnce(type, style) {
    known(type);
    var rgb = style && style.color ? rgbOf(style.color) : color;
    if (!markSelection(type, rgb, false)) {
      return false;
    }
    arm(null);
    return true;
  }

  var stroke = null;
  var strokeNode = null;
  var strokePointer = null;
  var strokeData = "";
  var strokeFrame = 0;
  var pointerDown = false;
  var settle = null;
  // a stamp being placed: `{annotation, page, from, pointer}`; it is pending
  // once the gesture ends
  var placing = null;

  // the eraser going over a page: `{page, pointer, at, saved, erased}`,
  // `saved` the file's marks it has not taken
  var erasing = null;

  // the selected stamp under a drag: `{mark, strokes, page, pointer, corner,
  // from}`, `strokes` where the drag has them, null before it moves
  var adjusting = null;
  // where a pointer went down with no tool armed: `{pointer, x, y}`
  var tap = null;

  function livePointer() {
    var gesture = placing || erasing || adjusting;
    return stroke ? strokePointer : gesture ? gesture.pointer : null;
  }

  /// One dom write per frame; a pen reports faster than the page paints.
  function flushStroke() {
    strokeFrame = 0;
    if (strokeNode) {
      strokeNode.setAttribute("d", strokeData);
    }
  }

  function scheduleFlush() {
    if (!strokeFrame) {
      strokeFrame = window.requestAnimationFrame(flushStroke);
    }
  }

  /// A drag fires `selectionchange` on every character it covers, so the mark
  /// waits for the gesture that makes it to end rather than taking the first
  /// character and tearing the selection out from under the pointer.
  function scheduleMark() {
    if (
      !options.markOnSelection ||
      !tool ||
      takesPointer(tool) ||
      pointerDown
    ) {
      return;
    }
    window.clearTimeout(settle);
    settle = window.setTimeout(function () {
      markSelection(tool, color, false);
    }, 50);
  }

  /// A link would take a dragged selection's end to the page's end.
  var dragging = false;
  var handles = false;

  function updateSelecting() {
    var selection = window.getSelection();
    document.documentElement.classList.toggle(
      "odr-selecting",
      dragging || (handles && selection !== null && !selection.isCollapsed),
    );
  }

  function inkTakes(event) {
    return (
      options.inkPointerTypes === null ||
      options.inkPointerTypes.indexOf(event.pointerType) !== -1
    );
  }

  function onPointerDown(event) {
    // another pointer cannot take over a stroke; the same one going down again
    // lost its pointerup and starts afresh
    if (livePointer() !== null && event.pointerId !== livePointer()) {
      return;
    }
    if (event.button === 0 && startAdjusting(event)) {
      return;
    }
    tap =
      tool === null && event.button === 0
        ? { pointer: event.pointerId, x: event.clientX, y: event.clientY }
        : null;
    pointerDown = true;
    // a new gesture supersedes a mark the previous one had queued
    window.clearTimeout(settle);
    dragging = !(event.target.closest && event.target.closest(".lk"));
    // handles move without pointer events
    handles = event.pointerType !== "mouse";
    updateSelecting();
    if (tool === "stamp" && event.button === 0) {
      startStamp(event);
      return;
    }
    if (
      (tool !== "ink" && tool !== "eraser") ||
      event.button !== 0 ||
      !inkTakes(event)
    ) {
      return;
    }
    var scale = layoutScale(shownPage());
    var x = event.clientX * scale;
    var y = event.clientY * scale;
    var page = pageAt(x, y);
    if (!page) {
      return;
    }
    event.preventDefault();
    var p = toBox(page, x, y);
    if (tool === "eraser") {
      erasing = {
        page: page,
        pointer: event.pointerId,
        at: p,
        saved: savedMarks(page),
        erased: false,
      };
      eraseTo(p);
      page.setPointerCapture(event.pointerId);
      return;
    }
    stroke = {
      id: nextId++,
      page: +page.getAttribute("data-odr-page"),
      type: "ink",
      strokes: [[p[0], p[1]]],
      color: color.slice(),
      width: width,
    };
    add(stroke);
    strokePointer = event.pointerId;
    strokeData = "M " + p[0] + " " + p[1];
    strokeNode = draw(stroke);
    page.setPointerCapture(event.pointerId);
  }

  function onPointerMove(event) {
    if (placing && event.pointerId === placing.pointer) {
      moveStamp(event);
      return;
    }
    if (adjusting && event.pointerId === adjusting.pointer) {
      adjust(event);
      return;
    }
    if (erasing && event.pointerId === erasing.pointer) {
      var scaled = layoutScale(erasing.page);
      eraseTo(
        toBox(erasing.page, event.clientX * scaled, event.clientY * scaled),
      );
      return;
    }
    if (!stroke || event.pointerId !== strokePointer) {
      return;
    }
    var page = pageOf(stroke.page);
    var points = stroke.strokes[0];
    // a synthetic event coalesces none, and is its own sample
    var samples =
      typeof event.getCoalescedEvents === "function"
        ? event.getCoalescedEvents()
        : [];
    if (samples.length === 0) {
      samples = [event];
    }
    var appended = false;
    var scale = layoutScale(page);
    for (var i = 0; i < samples.length; ++i) {
      var p = toBox(
        page,
        samples[i].clientX * scale,
        samples[i].clientY * scale,
      );
      // drop the sub-point jitter a pointer emits while nearly still
      if (
        Math.abs(p[0] - points[points.length - 2]) +
          Math.abs(p[1] - points[points.length - 1]) <
        0.5
      ) {
        continue;
      }
      points.push(p[0], p[1]);
      strokeData += " L " + p[0] + " " + p[1];
      appended = true;
    }
    if (appended) {
      scheduleFlush();
    }
  }

  function onPointerUp(event) {
    if (livePointer() !== null && event.pointerId !== livePointer()) {
      return;
    }
    if (adjusting) {
      endAdjusting(event);
      return;
    }
    if (tap && event.type === "pointerup" && event.pointerId === tap.pointer) {
      selectAt(event);
    }
    pointerDown = false;
    dragging = false;
    updateSelecting();
    scheduleMark();
    if (placing) {
      endStamp(event);
      return;
    }
    if (erasing) {
      if (event.type === "pointerup") {
        onPointerMove(event);
      }
      erasing = null;
      changed();
      return;
    }
    if (!stroke) {
      return;
    }
    if (event.type === "pointerup") {
      onPointerMove(event);
    }
    var points = stroke.strokes[0];
    if (points.length < 4) {
      // a tap with no drag leaves a dot, which is a legitimate mark
      points.push(points[0], points[1]);
      strokeData += " L " + points[0] + " " + points[1];
    }
    flushStroke();
    stroke = null;
    strokeNode = null;
    strokePointer = null;
    changed();
  }

  /// How far @p p is from the segment @p a to @p b.
  function pointDistance(p, a, b) {
    var dx = b[0] - a[0];
    var dy = b[1] - a[1];
    var length = dx * dx + dy * dy;
    var t = length
      ? ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / length
      : 0;
    t = Math.max(0, Math.min(1, t));
    return Math.hypot(a[0] + t * dx - p[0], a[1] + t * dy - p[1]);
  }

  /// Which side of the line @p a to @p b the point @p p is on, by its sign.
  function side(a, b, p) {
    return (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0]);
  }

  function segmentDistance(a, b, c, d) {
    if (
      side(a, b, c) * side(a, b, d) < 0 &&
      side(c, d, a) * side(c, d, b) < 0
    ) {
      return 0;
    }
    return Math.min(
      pointDistance(a, c, d),
      pointDistance(b, c, d),
      pointDistance(c, a, b),
      pointDistance(d, a, b),
    );
  }

  /// Whether the eraser touches @p mark on its way from @p a to @p b.
  function touches(mark, a, b) {
    var reach = options.eraserWidth / 2;
    if (mark.type === "ink") {
      reach += mark.width / 2;
      return mark.strokes.some(function (s) {
        for (var i = 0; i < s.length; i += 2) {
          // a stroke of one point is a dot
          var j = Math.min(i + 2, s.length - 2);
          if (
            segmentDistance(a, b, [s[i], s[i + 1]], [s[j], s[j + 1]]) <= reach
          ) {
            return true;
          }
        }
        return false;
      });
    }
    return mark.boxes.some(function (box) {
      var corners = [
        [box[0], box[1]],
        [box[2], box[1]],
        [box[2], box[3]],
        [box[0], box[3]],
      ];
      return (
        (a[0] >= box[0] && a[0] <= box[2] && a[1] >= box[1] && a[1] <= box[3]) ||
        corners.some(function (corner, i) {
          return segmentDistance(a, b, corner, corners[(i + 1) % 4]) <= reach;
        })
      );
    });
  }

  /// Takes every mark between the eraser's last point and @p to, whole, the
  /// file's too; a gesture is one step of the history however many it takes.
  function eraseTo(to) {
    var from = erasing.at;
    var index = +erasing.page.getAttribute("data-odr-page");
    erasing.at = to;
    var left = pending.filter(function (a) {
      return !isMark(a) || a.page !== index || !touches(a, from, to);
    });
    var taken = erasing.saved.filter(function (a) {
      return touches(a, from, to);
    });
    if (left.length === pending.length && taken.length === 0) {
      return;
    }
    erasing.saved = erasing.saved.filter(function (a) {
      return taken.indexOf(a) === -1;
    });
    left = left.concat(taken.map(erasure));
    if (erasing.erased) {
      pending = left;
    } else {
      commit(left);
      erasing.erased = true;
    }
    redraw();
  }

  /// The stamp's strokes in page-box points, upright on the page as shown: a
  /// tap's box centres it on the point at `stampWidth`, a dragged box fits it
  /// from the corner the drag started at, and the page holds it whole.
  function stampStrokes(page, from, to) {
    var pageWidth = page.offsetWidth * 0.75;
    var pageHeight = page.offsetHeight * 0.75;
    var dx = to[0] - from[0];
    var dy = to[1] - from[1];
    var tap = Math.abs(dx) < 4 && Math.abs(dy) < 4;
    // a box with no height to speak of states only a width, and so on
    var scale = tap
      ? Infinity
      : Math.min(
          Math.abs(dx) < 4 ? Infinity : Math.abs(dx) / stamp.width,
          Math.abs(dy) < 4 ? Infinity : Math.abs(dy) / stamp.height,
        );
    if (scale === Infinity) {
      scale = options.stampWidth / Math.max(stamp.width || stamp.height, 1e-6);
    }
    scale = Math.min(
      scale,
      pageWidth / Math.max(stamp.width, 1e-6),
      pageHeight / Math.max(stamp.height, 1e-6),
    );
    var w = stamp.width * scale;
    var h = stamp.height * scale;
    var x = tap ? from[0] - w / 2 : dx < 0 ? from[0] - w : from[0];
    var y = tap ? from[1] - h / 2 : dy < 0 ? from[1] - h : from[1];
    x = Math.max(0, Math.min(x, pageWidth - w));
    y = Math.max(0, Math.min(y, pageHeight - h));
    return stamp.strokes.map(function (s) {
      var out = [];
      for (var i = 0; i < s.length; i += 2) {
        var p = unturn(page, [x + s[i] * scale, y + s[i + 1] * scale]);
        out.push(p[0], p[1]);
      }
      return out;
    });
  }

  function startStamp(event) {
    var scale = layoutScale(shownPage());
    var page = pageAt(event.clientX * scale, event.clientY * scale);
    if (!page) {
      return;
    }
    event.preventDefault();
    if (placing) {
      // its pointerup was lost
      add(placing.annotation);
    }
    var from = toShown(page, event.clientX * scale, event.clientY * scale);
    var annotation = {
      id: nextId++,
      page: +page.getAttribute("data-odr-page"),
      type: "ink",
      stamp: true,
      strokes: stampStrokes(page, from, from),
      color: color.slice(),
      width: width,
    };
    placing = {
      annotation: annotation,
      page: page,
      from: from,
      pointer: event.pointerId,
    };
    strokeNode = draw(annotation);
    page.setPointerCapture(event.pointerId);
  }

  function moveStamp(event) {
    var scale = layoutScale(placing.page);
    var to = toShown(
      placing.page,
      event.clientX * scale,
      event.clientY * scale,
    );
    placing.annotation.strokes = stampStrokes(placing.page, placing.from, to);
    strokeData = inkPath(placing.annotation.strokes);
    scheduleFlush();
  }

  /// A cancelled gesture places nothing and keeps what redo would bring back;
  /// a placed stamp disarms the tool.
  function endStamp(event) {
    var annotation = placing.annotation;
    if (event.type === "pointerup") {
      moveStamp(event);
      flushStroke();
    }
    placing = null;
    strokeNode = null;
    if (event.type !== "pointerup") {
      redraw();
      return;
    }
    add(annotation);
    // first, since a host may arm another tool as it hears of this one going
    select(annotation.id);
    arm(null);
    changed();
  }

  // --- the handles of a placed stamp -----------------------------------------

  var grips = null;

  function selectedMark() {
    var marks = pending;
    if (typeof selected === "string") {
      var page = pageOf(+selected.split(":")[0]);
      marks = page ? savedMarks(page) : [];
    }
    return (
      marks.filter(function (a) {
        return a.id === selected;
      })[0] || null
    );
  }

  function select(id) {
    selected = id;
    drawHandles();
  }

  function drawHandles() {
    if (grips) {
      grips.remove();
      grips = null;
    }
    var mark = selectedMark();
    var page = mark && pageOf(mark.page);
    if (!page) {
      return;
    }
    grips = document.createElement("div");
    grips.className = "an-handles";
    ["nw", "ne", "se", "sw"].forEach(function (corner) {
      var handle = document.createElement("div");
      handle.setAttribute("data-odr-corner", corner);
      grips.appendChild(handle);
    });
    placeHandles(page, mark.strokes);
    frameOf(page).appendChild(grips);
  }

  function placeHandles(page, strokes) {
    var box = extentOf(strokes);
    grips.style.left = box[0] + "pt";
    grips.style.top = box[1] + "pt";
    grips.style.width = box[2] - box[0] + "pt";
    grips.style.height = box[3] - box[1] + "pt";
    // as the overlay of a page that has not loaded
    if (frameOf(page) === page) {
      var size = frameSize(page);
      grips.style.transformOrigin = -box[0] + "pt " + -box[1] + "pt";
      grips.style.transform = turnTransform(
        turnOf(page),
        size[0] + "px",
        size[1] + "px",
      );
    }
  }

  /// Selects the topmost stamp a tap is on, or none.
  function selectAt(event) {
    if (Math.hypot(event.clientX - tap.x, event.clientY - tap.y) > 5) {
      return;
    }
    var scale = layoutScale(shownPage());
    var page = pageAt(event.clientX * scale, event.clientY * scale);
    var p = page && toBox(page, event.clientX * scale, event.clientY * scale);
    var marks = page ? savedMarks(page).concat(pending) : [];
    var hit = marks.filter(function (a) {
      if (!a.stamp || a.page !== +page.getAttribute("data-odr-page")) {
        return false;
      }
      var box = extentOf(a.strokes);
      // a line has no height of its own to hit
      return (
        p[0] >= box[0] - 6 &&
        p[0] <= box[2] + 6 &&
        p[1] >= box[1] - 6 &&
        p[1] <= box[3] + 6
      );
    });
    select(hit.length > 0 ? hit[hit.length - 1].id : null);
  }

  /// Takes hold of the selected stamp where @p event is on its grips.
  function startAdjusting(event) {
    if (!grips || !grips.contains(event.target)) {
      return false;
    }
    var mark = selectedMark();
    var page = pageOf(mark.page);
    var scale = layoutScale(page);
    event.preventDefault();
    adjusting = {
      mark: mark,
      strokes: null,
      page: page,
      pointer: event.pointerId,
      corner: event.target.getAttribute("data-odr-corner"),
      from: toBox(page, event.clientX * scale, event.clientY * scale),
    };
    strokeNode = nodeOf(mark);
    page.setPointerCapture(event.pointerId);
    return true;
  }

  /// Moves the stamp with the pointer, or sizes it from the corner opposite
  /// the one held, in proportion. The page holds it whole either way.
  function adjust(event) {
    var scale = layoutScale(adjusting.page);
    var p = toBox(
      adjusting.page,
      event.clientX * scale,
      event.clientY * scale,
    );
    var size = frameSize(adjusting.page).map(function (length) {
      return length * 0.75;
    });
    var box = extentOf(adjusting.mark.strokes);
    var by = [p[0] - adjusting.from[0], p[1] - adjusting.from[1]];
    if (adjusting.strokes === null && by[0] === 0 && by[1] === 0) {
      return;
    }
    // each coordinate `v` goes to `origin + (v - origin) * factor + shift`
    var origin = [0, 0];
    var shift = [0, 0];
    var factor = 1;
    if (adjusting.corner === null) {
      shift = by.map(function (d, i) {
        return Math.max(-box[i], Math.min(d, size[i] - box[i + 2]));
      });
    } else {
      var right = adjusting.corner.indexOf("e") !== -1;
      var bottom = adjusting.corner.indexOf("s") !== -1;
      origin = [right ? box[0] : box[2], bottom ? box[1] : box[3]];
      var side = [
        (right ? box[2] : box[0]) - origin[0],
        (bottom ? box[3] : box[1]) - origin[1],
      ];
      var length = side[0] * side[0] + side[1] * side[1];
      if (length === 0) {
        return;
      }
      factor = 1 + (by[0] * side[0] + by[1] * side[1]) / length;
      factor = Math.max(factor, 12 / Math.sqrt(length));
      side.forEach(function (d, i) {
        if (d !== 0) {
          factor = Math.min(
            factor,
            (d > 0 ? size[i] - origin[i] : -origin[i]) / d,
          );
        }
      });
    }
    if (adjusting.strokes === null && adjusting.mark.saved) {
      strokeNode = drawInPlace(adjusting.mark);
    }
    adjusting.strokes = adjusting.mark.strokes.map(function (s) {
      return s.map(function (v, i) {
        return (
          origin[i % 2] + (v - origin[i % 2]) * factor + shift[i % 2]
        );
      });
    });
    strokeData = inkPath(adjusting.strokes);
    scheduleFlush();
    if (grips) {
      placeHandles(adjusting.page, adjusting.strokes);
    }
  }

  /// One drag is one step of the history; a cancelled one is none.
  function endAdjusting(event) {
    if (event.type === "pointerup") {
      adjust(event);
    }
    var mark = adjusting.mark;
    var strokes = adjusting.strokes;
    adjusting = null;
    strokeNode = null;
    if (event.type === "pointerup" && strokes !== null) {
      var moved = Object.assign({}, mark, { strokes: strokes });
      if (mark.saved) {
        delete moved.saved;
        moved.id = nextId++;
        commit(pending.concat([erasure(mark), moved]));
        selected = moved.id;
      } else if (pending.indexOf(mark) !== -1) {
        commit(
          pending.map(function (a) {
            return a === mark ? moved : a;
          }),
        );
      }
    }
    redraw();
    changed();
  }

  // --- the pages: removed, moved, turned and added ---------------------------

  /// What `pending` holds besides marks: `erasure`s, and `{id, type: "page",
  /// op, index, to, degrees}`, an op on the arrangement as the ones before it
  /// left it.
  function isMark(entry) {
    return entry.type !== "erase" && !isPageOp(entry);
  }

  function isPageOp(entry) {
    return entry.type === "page";
  }

  // the pages as rendered, `[{page, element}]`, read before any is moved
  var source = null;

  function sourcePages() {
    if (source === null) {
      source = pages().map(function (element) {
        return {
          page: +element.getAttribute("data-odr-page"),
          element: element,
        };
      });
    }
    return source;
  }

  /// `[{page, rotate}]` for a page of the source, `[{blank, rotate}]` for one
  /// added here, `blank` the id of the op that added it.
  function arrangement() {
    var slots = sourcePages().map(function (s) {
      return { page: s.page, rotate: 0 };
    });
    pending.forEach(function (e) {
      if (e.type !== "page") {
        return;
      }
      if (e.op === "remove") {
        slots.splice(e.index, 1);
      } else if (e.op === "move") {
        slots.splice(e.to, 0, slots.splice(e.index, 1)[0]);
      } else if (e.op === "rotate") {
        slots[e.index].rotate += e.degrees;
      } else {
        slots.splice(e.index, 0, { blank: e.id, rotate: 0 });
      }
    });
    return slots;
  }

  function quarterTurns(degrees) {
    return (((degrees / 90) % 4) + 4) % 4;
  }

  // what `shape` states, as a page has it of its own
  var SHAPE = ["width", "height", "page", "--odr-pdf-print-height"];
  var shapes = new WeakMap();
  var sheets = {};

  /// Sizes a page box, and the sheet it prints on, in css pixels.
  function shape(page, width, height) {
    var name =
      "odr-shaped-" + Math.round(width * 100) + "x" + Math.round(height * 100);
    if (!sheets[name]) {
      sheets[name] = document.createElement("style");
      sheets[name].textContent =
        "@page " + name + "{size:" + width + "px " + height + "px}";
      document.head.appendChild(sheets[name]);
    }
    page.style.width = width + "px";
    page.style.height = height + "px";
    page.style.setProperty("page", name);
    // whole pixels, as core writes it
    page.style.setProperty(
      "--odr-pdf-print-height",
      Math.floor(height) + "px",
    );
  }

  /// Turns a rendered page's content in its frame, the page box swapping its
  /// sides for an odd turn. The content of a page that has not loaded turns
  /// once it has.
  function turn(page, degrees) {
    var q = quarterTurns(degrees);
    var frame = frameOf(page);
    var framed = frame !== page;
    if (
      q === turnOf(page) &&
      (q === 0 || !framed || frame.style.transform !== "")
    ) {
      return;
    }
    if (!shapes.has(page)) {
      shapes.set(
        page,
        SHAPE.map(function (name) {
          return page.style.getPropertyValue(name);
        }),
      );
    }
    shapes.get(page).forEach(function (value, i) {
      page.style.setProperty(SHAPE[i], value);
    });
    if (framed) {
      frame.style.width = frame.style.height = frame.style.transform = "";
    }
    page.removeAttribute("data-odr-turn");
    if (q === 0) {
      return;
    }
    var w = getComputedStyle(page).width;
    var h = getComputedStyle(page).height;
    if (q % 2 === 1) {
      shape(page, parseFloat(h), parseFloat(w));
    }
    page.setAttribute("data-odr-turn", q);
    if (!framed) {
      return;
    }
    turnBox(frame, q, w, h);
  }

  var blanks = {};
  var anchor = null;
  var laidOut = null;

  /// The document's pages as `arrangement` has them, once any op has run. A
  /// removed page is taken out of the document, so the viewport counts it out.
  function layOut() {
    if (anchor === null && !pending.some(isPageOp)) {
      return;
    }
    var all = sourcePages();
    if (all.length === 0) {
      return;
    }
    if (anchor === null) {
      var last = all[all.length - 1].element;
      anchor = document.createComment(" odr-pages ");
      last.parentNode.insertBefore(anchor, last.nextSibling);
    }
    var parent = anchor.parentNode;
    var slots = arrangement();
    var byPage = {};
    all.forEach(function (s) {
      byPage[s.page] = s.element;
    });
    slots.forEach(function (slot) {
      if (slot.blank === undefined) {
        turn(byPage[slot.page], slot.rotate);
      }
    });
    var key = JSON.stringify(slots);
    if (key === laidOut) {
      return;
    }
    laidOut = key;
    var shown = slots.map(function (slot) {
      if (slot.blank === undefined) {
        return byPage[slot.page];
      }
      if (!blanks[slot.blank]) {
        blanks[slot.blank] = document.createElement("div");
        blanks[slot.blank].className = "p odr-page";
        blanks[slot.blank].setAttribute("data-odr-blank", "");
      }
      return blanks[slot.blank];
    });
    var next = anchor;
    for (var i = shown.length - 1; i >= 0; --i) {
      if (shown[i].nextSibling !== next || shown[i].parentNode !== parent) {
        parent.insertBefore(shown[i], next);
      }
      next = shown[i];
    }
    all
      .map(function (s) {
        return s.element;
      })
      .concat(
        Object.keys(blanks).map(function (id) {
          return blanks[id];
        }),
      )
      .forEach(function (element) {
        if (element.parentNode && shown.indexOf(element) === -1) {
          element.remove();
        }
      });
    // a blank page takes the shape of the page before it, as the saved one
    // does, or of the first
    var model = shown.filter(function (element) {
      return !element.hasAttribute("data-odr-blank");
    })[0];
    shown.forEach(function (element, i) {
      if (!element.hasAttribute("data-odr-blank")) {
        model = element;
        return;
      }
      var size = sizeOf(model);
      if (quarterTurns(slots[i].rotate) % 2 === 1) {
        size.reverse();
      }
      shape(element, size[0], size[1]);
    });
    document.dispatchEvent(new CustomEvent("odr-pages-change"));
  }

  /// Records a page op, if the arrangement can take it. A page of the source
  /// always stays.
  function arrange(op) {
    var slots = arrangement();
    var count = slots.length;
    var valid = function (i, end) {
      return typeof i === "number" && i % 1 === 0 && i >= 0 && i < end;
    };
    if (!valid(op.index, op.op === "insert" ? count + 1 : count)) {
      throw new RangeError("odr.annotation: no page " + op.index);
    }
    if (op.op === "move" && !valid(op.to, count)) {
      throw new RangeError("odr.annotation: no page " + op.to);
    }
    if (
      op.op === "rotate" &&
      (typeof op.degrees !== "number" || op.degrees % 90 !== 0)
    ) {
      throw new RangeError("odr.annotation: a page turns by 90 degrees");
    }
    if (
      (op.op === "move" && op.to === op.index) ||
      (op.op === "rotate" && op.degrees % 360 === 0)
    ) {
      return false;
    }
    if (
      op.op === "remove" &&
      slots[op.index].blank === undefined &&
      slots.filter(function (slot) {
        return slot.blank === undefined;
      }).length === 1
    ) {
      if (typeof odr.onAnnotationRefused === "function") {
        odr.onAnnotationRefused({ reason: "lastPage", page: op.index });
      }
      return false;
    }
    // the arrangement names every page the document keeps, and this view does
    // not know them all
    if (document.body.hasAttribute("data-odr-partial")) {
      if (typeof odr.onAnnotationRefused === "function") {
        odr.onAnnotationRefused({ reason: "partialDocument", page: op.index });
      }
      return false;
    }
    op.id = nextId++;
    op.type = "page";
    add(op);
    redraw();
    changed();
    return true;
  }

  function applyOptions() {
    var style = document.documentElement.style;
    style.setProperty("--odr-an-touch", options.touchAction);
    style.setProperty("--odr-an-overscroll", options.overscrollBehavior);
  }

  /// Fits the runs of the selection layer in @p root to their glyphs by letter
  /// spacing, where the `text-justify` that does it is missing: there a run's
  /// spaces take all the width it lacks, and a mark sits beside its word.
  function fitRuns(root) {
    if (root.getClientRects().length === 0) {
      return;
    }
    var runs = Array.prototype.slice.call(
      root.querySelectorAll(".sel .sr:not([style])"),
    );
    function widths() {
      return runs.map(function (run) {
        return parseFloat(getComputedStyle(run).width);
      });
    }
    var stated = widths();
    runs.forEach(function (run) {
      run.style.width = "auto";
    });
    var natural = widths();
    runs.forEach(function (run, i) {
      var spacing = (stated[i] - natural[i]) / run.textContent.length;
      run.style.width = "";
      run.style.letterSpacing = spacing + "px";
    });
  }

  function fitChunk(event) {
    // any other has no geometry yet
    if (event.target.classList.contains("odr-chunk-near")) {
      fitRuns(event.target);
    }
  }

  if (!CSS.supports("text-justify", "inter-character")) {
    document.fonts.ready.then(function () {
      document
        .querySelectorAll(".p:not(.odr-chunk), .odr-chunk-near")
        .forEach(fitRuns);
      document.addEventListener("odr-chunk-near", fitChunk);
      document.addEventListener("odr-chunk-filled", fitChunk);
      document.addEventListener("odr-page-change", function (event) {
        var page = document.querySelectorAll(".odr-page")[event.detail.page];
        if (page !== undefined) {
          fitRuns(page);
        }
      });
    });
  }

  document.addEventListener("pointerdown", onPointerDown);
  document.addEventListener("pointermove", onPointerMove);
  document.addEventListener("pointerup", onPointerUp);
  document.addEventListener("pointercancel", onPointerUp);
  document.addEventListener("selectionchange", function () {
    updateSelecting();
    scheduleMark();
  });
  window.addEventListener("resize", redraw);
  // a page that loads replaces what its empty box held, the marks too
  document.addEventListener("odr-chunk-filled", redraw);
  applyOptions();

  odr.annotation = {
    /// null, "highlight", "underline", "strikeOut", "squiggly", "ink",
    /// "stamp", which needs a stamp set, or "eraser", which takes each mark it
    /// touches whole.
    setTool: arm,
    getTool: function () {
      return tool;
    },
    /// A tool button: marks a selection once, else arms @p type or disarms
    /// it. @p style is `{color, width}`. Answers the tool left armed.
    press: function (type, style) {
      if (markOnce(type, style)) {
        return tool;
      }
      if (type && type === tool) {
        arm(null);
      } else {
        applyStyle(style);
        arm(type);
      }
      return tool;
    },
    /// Marks a selection once, as `press` does, else restyles @p type if it is
    /// armed. Answers the tool left armed.
    recolor: function (type, style) {
      if (!markOnce(type, style) && type && type === tool) {
        applyStyle(style);
      }
      return tool;
    },
    /// DeviceRGB, each component in [0, 1].
    setColor: function (value) {
      color = rgbOf(value);
    },
    setWidth: function (value) {
      width = widthOf(value);
    },
    /// What the "stamp" tool places, such as a signature the host keeps:
    /// `{strokes: [[x0, y0, x1, y1, ...], ...]}`, y-down, in any unit, since
    /// only its proportions count. A tap places it, or a drag sizes it; it is
    /// written as ink in the pen's colour and width. It can be dragged and
    /// sized by the handles it shows, which a tap on it brings back, in a
    /// file opened later too. Null disarms it.
    setStamp: function (value) {
      if (value === null || value === undefined) {
        stamp = null;
        if (tool === "stamp") {
          arm(null);
        }
        return;
      }
      var strokes = value.strokes;
      var valid =
        Array.isArray(strokes) &&
        strokes.length > 0 &&
        strokes.every(function (s) {
          return (
            Array.isArray(s) &&
            s.length >= 2 &&
            s.length % 2 === 0 &&
            s.every(function (v) {
              return typeof v === "number" && isFinite(v);
            })
          );
        });
      if (!valid) {
        throw new Error("odr.annotation: a stamp is strokes of x, y pairs");
      }
      var box = extentOf(strokes);
      stamp = {
        strokes: strokes.map(function (s) {
          return s.map(function (v, i) {
            return v - box[i % 2];
          });
        }),
        width: box[2] - box[0],
        height: box[3] - box[1],
      };
    },
    /// Merged into what is set; an unknown key throws.
    setOptions: function (value) {
      var keys = Object.keys(value || {});
      keys.forEach(function (key) {
        if (!Object.prototype.hasOwnProperty.call(options, key)) {
          throw new Error("odr.annotation: unknown option " + key);
        }
      });
      keys.forEach(function (key) {
        options[key] = copyArrays(value[key]);
      });
      applyOptions();
    },
    getOptions: function () {
      return snapshot(options);
    },
    /// Marks the selection with the armed tool, and answers whether anything
    /// was added. The selection is left standing.
    mark: function () {
      return markSelection(tool, color, true);
    },
    /// Snapshot of pending annotations, newest last, in page-box points.
    list: function () {
      return pending.filter(isMark).map(snapshot);
    },
    remove: function (id) {
      var left = pending.filter(function (a) {
        return a.id !== id;
      });
      if (left.length < pending.length) {
        commit(left);
        redraw();
        changed();
      }
    },
    /// Takes back the last change, a removed or erased mark too.
    undo: function () {
      step(past, undone);
    },
    /// Brings back what `undo` took last, until anything else changes.
    redo: function () {
      step(undone, past);
    },
    /// Drops what is pending and the history with it.
    clear: function () {
      placing = null;
      erasing = null;
      if (pending.length + past.length + undone.length === 0) {
        redraw();
        return;
      }
      pending = [];
      past = [];
      undone = [];
      redraw();
      changed();
    },
    /// The pages in order: `{page, rotate}` for a page of the document, its
    /// `data-odr-page`, or `{blank: true, rotate}`; `rotate` is the degrees
    /// clockwise turned here. The page ops take an index into this list,
    /// count in `onAnnotationChange` and undo like a mark; each answers
    /// whether it changed anything.
    getPages: function () {
      return arrangement().map(function (slot) {
        return slot.blank === undefined
          ? { page: slot.page, rotate: slot.rotate }
          : { blank: true, rotate: slot.rotate };
      });
    },
    /// Not the last page of the document's own, which `onAnnotationRefused`
    /// tells.
    removePage: function (index) {
      return arrange({ op: "remove", index: index });
    },
    /// @p to is the index the page ends at.
    movePage: function (index, to) {
      return arrange({ op: "move", index: index, to: to });
    },
    /// @p degrees clockwise, a multiple of 90; 90 when unstated.
    rotatePage: function (index, degrees) {
      return arrange({
        op: "rotate",
        index: index,
        degrees: degrees === undefined ? 90 : degrees,
      });
    },
    /// A blank page at @p index, the shape of the page before it.
    insertPage: function (index) {
      return arrange({ op: "insert", index: index });
    },
    /// The payload `PdfFile::annotate` takes, in pdf user space.
    /// Version 2, with the pages to keep in order, once a page op has run.
    getAnnotations: function () {
      var arranged = pending.some(isPageOp);
      var kept = odr.annotation.getPages();
      var shown = kept.map(function (slot) {
        return slot.page;
      });
      var payload = {
        version: arranged ? 2 : 1,
        annotations: pending
          .filter(function (a) {
            return !isPageOp(a) && shown.indexOf(a.page) !== -1;
          })
          .map(function (a) {
            if (a.type === "erase") {
              return {
                page: a.page,
                type: "erase",
                reference: a.saved.split(" ").map(Number),
              };
            }
            var page = pageOf(a.page);
            if (a.type === "ink") {
              return {
                page: a.page,
                type: "ink",
                stamp: a.stamp === true,
                strokes: a.strokes.map(function (s) {
                  var out = [];
                  for (var i = 0; i < s.length; i += 2) {
                    var p = toUserSpace(page, s[i], s[i + 1]);
                    out.push(p[0], p[1]);
                  }
                  return out;
                }),
                width: a.width,
                color: a.color,
              };
            }
            return {
              page: a.page,
              type: a.type,
              quads: a.boxes.map(function (b) {
                // upper-left, upper-right, lower-left, lower-right
                var ul = toUserSpace(page, b[0], b[1]);
                var ur = toUserSpace(page, b[2], b[1]);
                var ll = toUserSpace(page, b[0], b[3]);
                var lr = toUserSpace(page, b[2], b[3]);
                return [ul[0], ul[1], ur[0], ur[1], ll[0], ll[1], lr[0], lr[1]];
              }),
              color: a.color,
            };
          }),
      };
      if (arranged) {
        payload.pages = kept;
      }
      return JSON.stringify(payload);
    },
  };
})();
