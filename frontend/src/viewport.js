(function () {
  "use strict";

  var odr = (window.odr = window.odr || {});

  var root = document.documentElement;
  var body = document.body;

  var minZoom = 0.1;
  var maxZoom = 10;

  var framed = window.top !== window.self;

  function declared(name) {
    return getComputedStyle(root).getPropertyValue(name).trim();
  }

  // A number is the css stating the fit; `view` and `auto` ask us to measure
  // it. `auto` only in a frame, where the viewport meta tag is inert.
  var stated = declared("--odr-fit");
  var measures = stated === "view" || (stated === "auto" && framed);
  var fit = measures ? 1 : parseFloat(stated) || 1;
  var paginationRoot = document.querySelector("[data-odr-pagination]");
  var pageFit =
    paginationRoot && paginationRoot.getAttribute("data-odr-page-fit");
  var fitWidth = 0;

  function paginationFit() {
    if (!pageFit) return;
    var paged =
      paginationRoot.classList.contains("odr-pagination-active") ||
      paginationRoot.querySelector(".odr-pagination-original .odr-page-outer");
    fitWidth =
      paged && pageFit === "auto"
        ? Number(paginationRoot.getAttribute("data-odr-page-fit-width")) || 0
        : 0;
    measures =
      !!paged &&
      (pageFit === "view" || (pageFit === "auto" && (framed || fitWidth > 0)));
    if (!measures) fit = 1;
  }

  // `null` while the view follows the fit.
  var pinned = parseFloat(declared("--odr-zoom"));
  if (!isFinite(pinned)) {
    pinned = null;
  }

  // The width the anchor below was taken at: a scroll arriving after the
  // viewport changed is the browser's doing, not the reader's.
  var width = 0;
  // Where the reader is, kept current: by the time a resize arrives the browser
  // has relaid out and moved the scroll.
  var held = null;
  // Our own scrolling, which must not be mistaken for the reader's.
  var restoring = false;
  // While the browser may still move the page after a change of the scale.
  var shifting = false;
  // Identifies the settling run below, so a newer one - or the reader - ends it.
  var settling = 0;

  function applied() {
    return pinned !== null ? pinned : fit;
  }

  // Webkit divides a stated `text-size-adjust` by the css zoom, so restating
  // the zoom as the percentage holds the type where its box is. Blink reads the
  // same percentage as a plain multiplier, hence the probe below.
  var adjustsText = false;
  var adjusted = "";

  function textAdjust(value) {
    adjusted = value;
    root.style.setProperty("-webkit-text-size-adjust", value);
    root.style.setProperty("text-size-adjust", value);
  }

  // A run against a stated length, so no rect convention enters. True in webkit
  // and in the engines that ignore the property; false where it scales the text
  // a second time.
  //
  // In a document of its own: a zoom on the body and an adjustment on the root
  // are inherited, so in the page they would restyle and lay out all of it,
  // twice.
  function textAdjustHolds() {
    var frame = document.createElement("iframe");
    frame.style.cssText =
      "position:absolute;top:0;left:0;width:400px;height:0;border:0;" +
      "visibility:hidden";
    body.appendChild(frame);
    var probe = frame.contentDocument;
    if (probe === null || probe.body === null) {
      body.removeChild(frame);
      return false;
    }
    probe.body.style.margin = "0";
    var ruler = probe.createElement("div");
    ruler.style.cssText =
      "position:absolute;top:0;left:0;width:400px;height:0;overflow:hidden";
    var run = probe.createElement("span");
    run.style.cssText = "font:100px/1 monospace;white-space:pre";
    run.textContent = "MMMMMMMMMM";
    ruler.appendChild(run);
    probe.body.appendChild(ruler);

    function ratio() {
      var length = ruler.getBoundingClientRect().width;
      return length ? run.getBoundingClientRect().width / length : 0;
    }

    var unzoomed = ratio();
    probe.body.style.zoom = "0.5";
    probe.documentElement.style.setProperty("-webkit-text-size-adjust", "50%");
    probe.documentElement.style.setProperty("text-size-adjust", "50%");
    var zoomed = ratio();
    body.removeChild(frame);

    return unzoomed > 0 && Math.abs(zoomed - unzoomed) < unzoomed / 50;
  }

  function zoomBody(zoom) {
    body.style.zoom = zoom;
    root.style.setProperty("--odr-zoom", zoom);
    if (adjustsText) {
      textAdjust(zoom * 100 + "%");
    }
  }

  // The natural width of what the body holds, measured unscaled.
  function contentWidth() {
    var zoom = body.style.zoom;
    var adjust = adjusted;
    // `1`, not empty: a stylesheet may carry a zoom of its own to fall back to.
    body.style.zoom = "1";
    // the percentage compensates a zoom this measurement removes
    if (adjust) {
      textAdjust("100%");
    }
    var natural = body.scrollWidth;
    body.style.zoom = zoom;
    if (adjust) {
      textAdjust(adjust);
    }
    return natural;
  }

  function measureFit() {
    var available = fitWidth || root.clientWidth;
    if (!available) {
      return fit;
    }
    var content = contentWidth();
    if (!content) {
      return fit;
    }
    // Only ever down: a page narrower than the viewport is shown at its size.
    return content > available ? available / content : 1;
  }

  // Whether `getBoundingClientRect` carries the zoom applied to the body;
  // webkit does not. Only decidable while a zoom is applied.
  var rectsZoomed = null;

  // Rect coordinates times this are viewport coordinates.
  function rectFactor() {
    var zoom = parseFloat(getComputedStyle(body).zoom);
    if (!isFinite(zoom) || zoom <= 0 || zoom === 1) {
      return 1;
    }
    if (rectsZoomed === null) {
      var probe = document.createElement("div");
      probe.style.cssText =
        "position:absolute;top:0;left:0;width:100px;height:100px;" +
        "box-sizing:content-box;margin:0;padding:0;border:0";
      body.appendChild(probe);
      var measured = probe.getBoundingClientRect().width;
      body.removeChild(probe);
      if (!measured) {
        return 1;
      }
      rectsZoomed = Math.abs(measured - 100 * zoom) < Math.abs(measured - 100);
    }
    return rectsZoomed ? 1 : zoom;
  }

  // @p element's box in viewport coordinates, shaped like a `DOMRect`.
  function boxOf(element) {
    var box = element.getBoundingClientRect();
    var factor = rectFactor();
    var left = box.left * factor;
    var top = box.top * factor;
    var width = box.width * factor;
    var height = box.height * factor;
    return {
      x: left,
      y: top,
      left: left,
      top: top,
      right: left + width,
      bottom: top + height,
      width: width,
      height: height,
    };
  }

  // The element under @p point, and how far into it that point sits - a
  // fraction of the scroll height cannot stand in, the height scales too. Only
  // a given point pins x; the page column centres itself.
  function anchor(point) {
    var x = point ? point.x : Math.floor(root.clientWidth / 2);
    var y = point ? point.y : 1;
    var element = document.elementFromPoint(x, y);
    if (!element) {
      return null;
    }
    var box = boxOf(element);
    return {
      element: element,
      x: point ? x : null,
      y: y,
      top: !point && window.scrollY <= 0,
      intoX: box.width ? (x - box.left) / box.width : 0,
      intoY: box.height ? (y - box.top) / box.height : 0,
    };
  }

  // `{x, y}`, or the `clientX`/`clientY` of a mouse or touch event.
  function point(value) {
    if (!value) {
      return null;
    }
    var x = value.x !== undefined ? value.x : value.clientX;
    var y = value.y !== undefined ? value.y : value.clientY;
    return isFinite(x) && isFinite(y) ? { x: x, y: y } : null;
  }

  function remember() {
    if (restoring) {
      return;
    }
    if (root.clientWidth !== width) {
      // The viewport changed without a resize event. What is on screen is the
      // browser's guess, not the reader's position, so fit from here instead.
      resized();
      return;
    }
    held = anchor();
  }

  function restore(target) {
    if (!target || !target.element.isConnected) {
      return;
    }
    var box = boxOf(target.element);
    var deltaY = box.top + target.intoY * box.height - target.y;
    var deltaX =
      target.x === null ? 0 : box.left + target.intoX * box.width - target.x;
    if (deltaX || deltaY) {
      window.scrollBy(deltaX, deltaY);
    }
  }

  function notify() {
    if (typeof odr.onZoomChange === "function") {
      odr.onZoomChange(applied(), pinned === null);
    }
  }

  // The browser applies a scroll offset of its own a few frames later, so
  // @p target is re-asserted until it settles. It has none to apply at the
  // top, where the next scroll is a host's, restoring a place after the load.
  function settle(target) {
    restoring = !!target && !target.top;
    shifting = true;
    restore(target);

    var token = ++settling;
    var frames = 30;
    (function again() {
      if (token !== settling) {
        // A newer run - or the reader - owns the state below now.
        return;
      }
      if (frames-- <= 0) {
        restoring = false;
        shifting = false;
        remember();
        settled();
        return;
      }
      if (restoring) {
        restore(target);
      }
      requestAnimationFrame(again);
    })();
  }

  function apply(target) {
    zoomBody(applied());

    settle(target);
    restateHeight();
    notify();
  }

  function resized() {
    if (root.clientWidth === width) {
      // Nothing that changes the scale: a height-only change, or a pinch,
      // where restoring would fight the reader.
      return;
    }

    var target = held;
    width = root.clientWidth;

    if (pinned !== null || !measures) {
      // The scale does not follow the viewport; the reader's place still does.
      settle(target);
      return;
    }

    fit = measureFit();
    apply(target);
  }

  function taken() {
    ++settling;
    restoring = false;
    shifting = false;
  }

  // `1` is actual size. Excludes the browser's own page and pinch zoom.
  odr.getZoom = function () {
    return applied();
  };

  odr.isZoomFitted = function () {
    return pinned === null;
  };

  // @p element's box in the coordinates `elementFromPoint` takes, for a host
  // hit-testing while a zoom is applied.
  odr.getViewportRect = function (element) {
    return element && typeof element.getBoundingClientRect === "function"
      ? boxOf(element)
      : null;
  };

  // @p focus, a pinch's midpoint, is the point that stays put across the
  // change; the top of the viewport where none is given.
  odr.setZoom = function (value, focus) {
    var next = Number(value);
    if (value === null || !isFinite(next)) {
      return applied();
    }
    pinned = Math.min(maxZoom, Math.max(minZoom, next));
    // read now, unlike a resize, which arrives relaid out
    apply(anchor(point(focus)));
    return applied();
  };

  odr.adjustZoom = function (factor, focus) {
    return odr.setZoom(factor ? applied() * Number(factor) : null, focus);
  };

  odr.resetZoom = function (focus) {
    pinned = null;
    var target = anchor(point(focus));
    if (measures) {
      fit = measureFit();
    }
    apply(target);
    return applied();
  };

  // Overrides `prefers-color-scheme` for a `system` render; `null` restores it.
  // An Android webview reports the app's theme, not the reader's choice.
  odr.setColorScheme = function (scheme) {
    var dark = "prefers-color-scheme: dark";
    var styles = document.querySelectorAll("style[media], link[media]");
    for (var i = 0; i < styles.length; ++i) {
      var style = styles[i];
      var media = style.getAttribute("data-odr-media") || style.media;
      if (media.indexOf(dark) < 0) {
        continue;
      }
      style.setAttribute("data-odr-media", media);
      style.media =
        scheme === "light" ? "not all" : scheme === "dark" ? "screen" : media;
    }
  };

  // The pages of a paged view (`single-page-layout.md`). The current one is
  // kept as the element, so an insert or a removal before it keeps it.
  var single = body.getAttribute("data-odr-page-layout") === "single";
  var pageList = document.getElementsByClassName("odr-page");
  var currentPage = null;
  // Where the current page was, to pick its neighbour once it is removed.
  var currentIndex = 0;
  var reported = null;
  var hashTimer = 0;

  function pageIndex(page) {
    return Array.prototype.indexOf.call(pageList, page);
  }

  // The 0-based page `#page=N` names, or null for none.
  function hashedIndex(hash) {
    var match = /^#(?:.*&)?page=(\d+)(?:&|$)/.exec(hash);
    return match === null ? null : parseInt(match[1], 10) - 1;
  }

  // The 0-based page `#page=N` names, or null for none or one past the last.
  function hashedPage(hash) {
    var index = hashedIndex(hash);
    return index !== null && index >= 0 && index < pageList.length
      ? index
      : null;
  }

  // Whether text pagination may still add pages: under `single` a page past
  // them is asked for, and turned to once it is there.
  function paginating() {
    var state = odr.pagination && odr.pagination.getState();
    return !!state && state.enabled && !state.complete;
  }
  var wantedPage = null;
  function want(index) {
    wantedPage = index;
    document.dispatchEvent(
      new CustomEvent("odr-page-wanted", {
        detail: { page: index === null ? -1 : index },
      }),
    );
  }

  // The page of a paginated text the caret is on.
  function caretPage() {
    var selection = window.getSelection();
    var node = selection && selection.focusNode;
    var element = node && (node.nodeType === 1 ? node : node.parentElement);
    var page = element && element.closest(".odr-page");
    return page && paginationRoot !== null && paginationRoot.contains(page)
      ? page
      : null;
  }

  // An image view, whose picture stands in the middle as a page alone does.
  var picture = body.classList.contains("odr-picture");

  // The height a page that shows alone is centred in. Not `100vh`, which leaves
  // out what a webview gains by showing a wide page smaller, and not
  // `innerHeight`, which changes as the reader pinches.
  function stateHeight() {
    var probe = document.createElement("div");
    probe.style.cssText =
      "position:fixed;top:0;bottom:0;left:0;width:0;visibility:hidden";
    root.appendChild(probe);
    var height = Math.floor(probe.getBoundingClientRect().height);
    root.removeChild(probe);
    if (height > 0) {
      root.style.setProperty("--odr-view-height", height + "px");
    }
  }

  // A page of another width changes the height a webview shows, two frames
  // later.
  function restateHeight() {
    if (picture || body.hasAttribute("data-odr-page-alone")) {
      requestAnimationFrame(function () {
        requestAnimationFrame(stateHeight);
      });
    }
  }

  // What a page that shows alone leaves free above it, which is no place in
  // the document. One taller than the screen has the margin of any page.
  function aloneAbove() {
    var page = single ? currentPage : pageList[0];
    if (!page || !body.hasAttribute("data-odr-page-alone")) {
      return 0;
    }
    var box = boxOf(page);
    return box.height < window.innerHeight ? Math.max(0, box.top) : 0;
  }

  // One page shows: the current one under `single`, or the only one there is,
  // once pagination is sure of that.
  function markAlone() {
    body.toggleAttribute(
      "data-odr-page-alone",
      single ? currentPage !== null : pageList.length === 1 && !paginating(),
    );
    restateHeight();
  }

  // Under `single`, the body naming a current page turns on the rule that
  // hides the others; before it does, every page shows.
  function mark(page) {
    if (currentPage !== null && currentPage !== page) {
      currentPage.classList.remove("odr-page-current");
    }
    currentPage = page;
    currentIndex = pageIndex(page);
    if (single) {
      page.classList.add("odr-page-current");
      body.setAttribute("data-odr-page-current", "");
    }
    markAlone();
  }

  if (picture || pageList.length > 0 || paginationRoot !== null) {
    stateHeight();
    window.addEventListener("resize", stateHeight);
    if (window.visualViewport) {
      window.visualViewport.addEventListener("resize", stateHeight);
    }
  }

  // Before the fit is measured, which measures the shown page alone.
  var opening = pageList.length > 0 ? hashedPage(window.location.hash) : null;
  if (pageList.length > 0) {
    mark(pageList[opening === null ? 0 : opening]);
  } else if (single && paginating()) {
    var asked = hashedIndex(window.location.hash);
    if (asked !== null && asked > 0) {
      want(asked);
    }
  }

  // Before the first measurement, so every one of them reads the same state.
  adjustsText = textAdjustHolds();
  width = root.clientWidth;
  paginationFit();
  if (measures && pinned === null) {
    fit = measureFit();
  }
  // Restated inline so a css-stated zoom carries the adjustment with it.
  if (applied() !== 1) {
    zoomBody(applied());
  }
  remember();

  window.addEventListener("scroll", remember, { passive: true });
  window.addEventListener("resize", resized);
  if (window.visualViewport) {
    window.visualViewport.addEventListener("resize", resized);
  }
  // Anything the reader does ends the re-assertion above.
  function interrupted() {
    taken();
    endSeek();
  }
  window.addEventListener("wheel", interrupted, { passive: true });
  window.addEventListener("touchstart", interrupted, { passive: true });
  // a finger down since before a relayout, once the place is there again
  window.addEventListener(
    "touchmove",
    function () {
      if (seeking !== null && seeking.reached) {
        interrupted();
      }
    },
    { passive: true },
  );
  window.addEventListener("keydown", interrupted);
  // dragging the scroll bar
  window.addEventListener("mousedown", interrupted, { passive: true });

  // The browser lays out a chunk within a screen of the viewport, and not one
  // further away, so it holds the layout of a few chunks at a time. A chunk
  // that becomes near says so, because what is in it has no geometry before.
  // A held chunk stays near: something drawn in it reaches past it.
  function setNear(chunk, isNear) {
    if (isNear) {
      load(chunk);
    }
    if (chunk.classList.contains("odr-chunk-near") === isNear) {
      return;
    }
    chunk.classList.toggle("odr-chunk-near", isNear);
    if (isNear) {
      chunk.dispatchEvent(new CustomEvent("odr-chunk-near", { bubbles: true }));
    }
  }

  // A chunk that names its source has its content in a script of its own,
  // which puts it in through `odr.chunks.fill` (`lazy-loading.md` decision 2).
  // A script loads over HTTP and from a file alike.
  var loads = new WeakMap();

  function load(chunk) {
    var pending = loads.get(chunk);
    if (pending !== undefined) {
      return pending;
    }
    var source = chunk.getAttribute("data-odr-chunk-src");
    if (source === null) {
      return Promise.resolve();
    }
    chunk.setAttribute("data-odr-chunk-loading", "");
    pending = new Promise(function (resolve, reject) {
      var script = document.createElement("script");
      script.src = source;
      function finished(error) {
        loads.delete(chunk);
        chunk.removeAttribute("data-odr-chunk-loading");
        script.remove();
        if (error) {
          reject(new Error("Could not load chunk: " + source));
        } else {
          resolve();
        }
      }
      script.onload = function () {
        finished(chunk.hasAttribute("data-odr-chunk-src"));
      };
      script.onerror = function () {
        finished(true);
      };
      document.head.appendChild(script);
    });
    loads.set(chunk, pending);
    // Viewport loads have no caller waiting; loadAll still sees the rejection.
    pending.catch(function () {});
    return pending;
  }

  // The text of the chunks that have not loaded, by chunk key, which the
  // scripts of the search index state (`lazy-loading.md` decision 4), folded
  // where `search.js` is there to fold it. A script that failed has no text,
  // and is not asked for again.
  var texts = {};
  var indexes = {};

  function loadIndex(source, then) {
    var state = indexes[source];
    if (state === undefined) {
      state = indexes[source] = { done: false, waiting: [] };
      var script = document.createElement("script");
      script.src = source;
      script.onload = script.onerror = function () {
        script.remove();
        state.done = true;
        state.waiting.forEach(function (waiting) {
          waiting();
        });
        state.waiting = [];
      };
      document.head.appendChild(script);
    }
    if (state.done) {
      then();
    } else {
      state.waiting.push(then);
    }
  }

  var chunks = document.getElementsByClassName("odr-chunk");

  function observed(entries) {
    entries.forEach(function (entry) {
      setNear(entry.target, entry.isIntersecting);
    });
  }

  // The document as the root, because a frame from another origin ignores the
  // margin of the implicit one; a browser that takes no document as a root
  // takes the implicit one.
  var near = null;
  if (typeof IntersectionObserver === "function") {
    try {
      near = new IntersectionObserver(observed, {
        root: document,
        rootMargin: "100% 0px",
      });
    } catch (e) {
      near = new IntersectionObserver(observed, { rootMargin: "100% 0px" });
    }
  }
  for (var i = 0; i < chunks.length; ++i) {
    if (near !== null) {
      near.observe(chunks[i]);
    } else {
      setNear(chunks[i], true);
    }
  }

  // Lays out the chunk that holds @p element. Observed anew, so the observer
  // takes it back once it is far, though it saw no change.
  function showChunk(element) {
    var chunk = element.closest(".odr-chunk");
    if (chunk !== null) {
      setNear(chunk, true);
      if (near !== null) {
        near.unobserve(chunk);
        near.observe(chunk);
      }
    }
  }

  // The same, and under `single`, turns to its page.
  function showElement(element) {
    var page = single ? element.closest(".odr-page") : null;
    if (page !== null && page !== currentPage) {
      turnTo(page, false);
    }
    showChunk(element);
  }

  // Chromium 91 keeps what a text clip drew before its font arrived, which is
  // nothing. Only a change inside the clip makes it draw again.
  function redrawTextClips() {
    var clips = document.querySelectorAll("clipPath");
    for (var i = 0; i < clips.length; ++i) {
      var last = clips[i].lastElementChild;
      if (last !== null && last.localName === "text") {
        clips[i].appendChild(last);
      }
    }
  }
  if (document.fonts && document.fonts.addEventListener) {
    document.fonts.ready.then(redrawTextClips);
    // a page that loads later brings fonts of its own
    document.fonts.addEventListener("loadingdone", redrawTextClips);
  }

  odr.chunks = {
    // Loads every chunk without changing the selected page or viewport.
    // Resolves once all scripts have filled their chunks; rejects on failure.
    loadAll: function () {
      var pending = Array.prototype.map.call(chunks, load);
      function notify(detail) {
        if (typeof odr.onChunksLoaded === "function") {
          odr.onChunksLoaded(detail);
        }
      }
      return Promise.all(pending).then(
        function () {
          notify({ success: true });
        },
        function (error) {
          notify({ success: false, message: error.message });
          throw error;
        },
      );
    },
    // Lays out the chunk that holds @p element, so it can be measured and
    // scrolled to, which no place held before undoes. Under `single`, its page
    // becomes the one shown.
    show: function (element) {
      interrupted();
      showElement(element);
    },
    // Loads the chunk @p element is, or is in, without showing it. Resolves
    // once its script has filled it, at once where there is nothing to load.
    load: function (element) {
      var chunk = element.closest(".odr-chunk");
      return chunk === null ? Promise.resolve() : load(chunk);
    },
    // Puts the content of chunk @p index in, which its script states.
    fill: function (index, html) {
      var chunk = document.querySelector('[data-odr-chunk="' + index + '"]');
      if (chunk === null) {
        return;
      }
      chunk.innerHTML = html;
      delete texts[index];
      chunk.removeAttribute("data-odr-chunk-src");
      chunk.removeAttribute("data-odr-chunk-loading");
      chunk.dispatchEvent(
        new CustomEvent("odr-chunk-filled", { bubbles: true }),
      );
    },
    // Keeps the text of the chunks that a script of the search index states
    // and that have not loaded since.
    text: function (byKey) {
      var fold =
        typeof odr.foldSearchText === "function" ? odr.foldSearchText : null;
      for (var key in byKey) {
        if (!Object.prototype.hasOwnProperty.call(byKey, key)) {
          continue;
        }
        var chunk = document.querySelector('[data-odr-chunk="' + key + '"]');
        if (chunk !== null && chunk.hasAttribute("data-odr-chunk-src")) {
          texts[key] = {
            text: fold === null ? byKey[key] : fold(byKey[key]),
            folded: fold !== null,
          };
        }
      }
    },
    // The chunks that have not loaded, in document order, each with its text
    // or null and whether that is folded, once the index scripts have loaded.
    // The first chunk of a group names the script of the group, which is
    // loaded only while a chunk of the group has not.
    pending: function (then) {
      var waiting = [];
      var sources = [];
      var group = null;
      for (var i = 0; i < chunks.length; ++i) {
        group = chunks[i].getAttribute("data-odr-chunk-text") || group;
        if (chunks[i].hasAttribute("data-odr-chunk-src")) {
          waiting.push(chunks[i]);
          if (group !== null && sources.indexOf(group) === -1) {
            sources.push(group);
          }
        }
      }
      var left = sources.length + 1;
      function loaded() {
        if (--left > 0) {
          return;
        }
        then(
          waiting
            .filter(function (chunk) {
              return chunk.hasAttribute("data-odr-chunk-src");
            })
            .map(function (chunk) {
              var text = texts[chunk.getAttribute("data-odr-chunk")];
              return text === undefined
                ? { chunk: chunk, text: null, folded: false }
                : { chunk: chunk, text: text.text, folded: text.folded };
            }),
        );
      }
      sources.forEach(function (source) {
        loadIndex(source, loaded);
      });
      loaded();
    },
    // Watches a chunk that a script added, as the view writes them.
    observe: function (chunk) {
      if (near !== null) {
        near.observe(chunk);
      } else {
        setNear(chunk, true);
      }
    },
  };
  // Lays out every chunk, and off screen the pages `single` hides, until the
  // returned element is removed: a font loads once a layout asks for it.
  function layOutAll() {
    var style = document.createElement("style");
    style.textContent =
      "@media screen{.odr-chunk{content-visibility:visible!important}" +
      "[data-odr-page-current] .odr-page:not(.odr-page-current){" +
      "display:block!important;position:fixed!important;left:-99999px!important}}";
    document.head.appendChild(style);
    void body.offsetHeight;
    return style;
  }

  function imageLoaded(image) {
    image.loading = "eager";
    return new Promise(function (resolve) {
      if (image.complete) {
        resolve();
        return;
      }
      image.addEventListener("load", resolve, { once: true });
      image.addEventListener("error", resolve, { once: true });
    });
  }

  var defaultTimeout = 30000;

  function timeLimit(options) {
    var limit = options && options.timeout;
    // a longer delay than a timer takes would end at once
    return typeof limit === "number" && limit >= 0
      ? Math.min(limit, 0x7fffffff)
      : defaultTimeout;
  }

  // Loads what a print needs, as `beforeprint` cannot wait for it: every
  // chunk, and the fonts and images of the page. Always resolves, and reports
  // to `odr.onPrintReady`, at the latest after `timeout` milliseconds (30000):
  // `{complete}`, false where a chunk did not load or the time ran out. An
  // image or a font that fails to load does not count.
  odr.preparePrint = function (options) {
    var all = Array.prototype.slice.call(chunks);
    var layout = null;
    var over = false;
    var timer = 0;
    var loaded = Promise.all(
      all.map(function (chunk) {
        return load(chunk).then(
          function () {
            return true;
          },
          function () {
            return false;
          },
        );
      }),
    ).then(function (results) {
      if (over) {
        return false;
      }
      layout = layOutAll();
      var waits = Array.prototype.map.call(
        document.querySelectorAll("img"),
        imageLoaded,
      );
      if (document.fonts && document.fonts.ready) {
        waits.push(document.fonts.ready);
      }
      return Promise.all(waits).then(function () {
        return results.indexOf(false) < 0;
      });
    });
    var late = new Promise(function (resolve) {
      timer = setTimeout(resolve, timeLimit(options), false);
    });
    return Promise.race([loaded, late]).then(function (complete) {
      clearTimeout(timer);
      over = true;
      if (layout !== null) {
        layout.remove();
      }
      var detail = { complete: complete };
      if (typeof odr.onPrintReady === "function") {
        odr.onPrintReady(detail);
      }
      return detail;
    });
  };

  // The hash follows the current page, late: a browser limits how often a
  // page may replace its history entry, and a scroll passes many pages.
  function writeHash() {
    clearTimeout(hashTimer);
    hashTimer = setTimeout(function () {
      if (currentPage === null) {
        return;
      }
      var hash = "#page=" + (pageIndex(currentPage) + 1);
      if (window.location.hash === hash) {
        return;
      }
      try {
        history.replaceState(history.state, "", hash);
      } catch (e) {
        // an `about:srcdoc` frame has no URL of its own to write
      }
    }, 250);
  }

  function pageChanged() {
    var page = currentPage === null ? null : pageIndex(currentPage);
    var count = pageList.length;
    if (
      reported !== null &&
      reported.page === page &&
      reported.count === count
    ) {
      return;
    }
    reported = { page: page, count: count };
    writeHash();
    // for the page's own scripts: the sheet scripts follow the sheet shown
    document.dispatchEvent(
      new CustomEvent("odr-page-change", {
        detail: { page: page, count: count },
      }),
    );
    if (typeof odr.onPageChange === "function") {
      odr.onPageChange({ page: page, count: count });
    }
  }

  // Makes @p page current: shown under `single`, and with @p scroll, scrolled
  // to its top.
  function turnTo(page, scroll) {
    mark(page);
    // a settling run would scroll back to where the reader was, and what it
    // guards against would move @p page
    var late = shifting;
    taken();
    showChunk(page);
    if (single) {
      [pageList[currentIndex - 1], pageList[currentIndex + 1]].forEach(
        function (neighbour) {
          if (neighbour !== undefined) {
            load(neighbour);
          }
        },
      );
      // a page of another size fits anew
      if (measures && pinned === null) {
        var next = measureFit();
        if (next !== fit) {
          fit = next;
          zoomBody(applied());
          late = true;
          notify();
        }
      }
    }
    if (scroll) {
      page.scrollIntoView({ block: "start", inline: "nearest" });
      if (late) {
        held = {
          element: page,
          x: null,
          y: boxOf(page).top,
          top: false,
          intoX: 0,
          intoY: 0,
        };
        settle(held);
      }
    }
    remember();
    pageChanged();
  }

  // The first page whose foot is below the top of the viewport, by more than
  // the pixel a webview leaves of the page before after scrolling to one.
  function topPage() {
    var low = 0;
    var high = pageList.length - 1;
    var found = null;
    while (low <= high) {
      var middle = (low + high) >> 1;
      if (pageList[middle].getBoundingClientRect().bottom > 2) {
        found = pageList[middle];
        high = middle - 1;
      } else {
        low = middle + 1;
      }
    }
    return found;
  }

  // The current page under `continuous`: while the place turned to is held,
  // that page, whatever the browser scrolls to in between.
  function readPage() {
    return restoring && held !== null && held.element === currentPage
      ? currentPage
      : topPage();
  }

  // A timer, not a frame: a page in the background gets few frames, and its
  // host still wants to know.
  var tracking = 0;
  function track() {
    if (tracking !== 0) {
      return;
    }
    tracking = setTimeout(function () {
      tracking = 0;
      var page = readPage();
      if (page !== null && page !== currentPage) {
        mark(page);
        pageChanged();
      }
    }, 100);
  }

  // An insert, a removal, a move or their undo: a removed current page
  // hands over to the one now in its place, else the one before.
  function refreshPages() {
    var previous = applied();
    markAlone();
    paginationFit();
    if (measures && pinned === null) fit = measureFit();
    // Ordinary edits must not restart scroll restoration at an unchanged fit.
    if (Math.abs(applied() - previous) > 0.000001) {
      apply(anchor());
    }
    if (wantedPage !== null && (pageList[wantedPage] || !paginating())) {
      var index = Math.min(wantedPage, pageList.length - 1);
      want(null);
      if (index >= 0 && seeking === null) {
        turnTo(pageList[index], true);
        return;
      }
    }
    if (pageList.length === 0) {
      currentPage = null;
    } else if (currentPage === null || !currentPage.isConnected) {
      // a relayout has the page again once it reaches it
      if (pageList[currentIndex] || !paginating()) {
        mark(pageList[Math.min(currentIndex, pageList.length - 1)]);
      } else {
        return;
      }
    } else {
      currentIndex = pageIndex(currentPage);
    }
    pageChanged();
  }

  if (paginationRoot !== null || pageList.length > 0) {
    reported = {
      page: currentPage === null ? null : pageIndex(currentPage),
      count: pageList.length,
    };
    document.dispatchEvent(
      new CustomEvent("odr-page-change", { detail: reported }),
    );
    // under `single`, loads the neighbours of the page it opens at
    if (currentPage !== null && (single || opening !== null)) {
      turnTo(currentPage, !single);
    }
    if (!single) {
      window.addEventListener("scroll", track, { passive: true });
    }
    window.addEventListener("hashchange", function () {
      var index = hashedIndex(window.location.hash);
      if (index !== null && index !== pageIndex(currentPage)) {
        odr.setPage(index);
      }
    });

    document.addEventListener("odr-pagination-change", function () {
      refreshPages();
      if (seeking !== null) {
        seek();
      }
    });
    // a pdf page turned, which changes no child
    document.addEventListener("odr-pages-change", refreshPages);
    if (single && paginationRoot !== null) {
      // Typing past the foot of the page or an undo elsewhere; not a relayout
      // that puts the caret back on its page while the reader is on another.
      var caretAt = null;
      document.addEventListener("selectionchange", function () {
        var page = caretPage();
        if (page === null) {
          return;
        }
        var selection = window.getSelection();
        var at = odr.documentView.sourcePoint(
          selection.focusNode,
          selection.focusOffset,
        );
        var same =
          at !== null &&
          caretAt !== null &&
          at.element === caretAt.element &&
          at.offset === caretAt.offset;
        caretAt = at;
        if (same) {
          return;
        }
        if (page !== currentPage) {
          turnTo(page, true);
        }
      });
    }
    if (typeof MutationObserver === "function" && pageList.length > 0) {
      new MutationObserver(refreshPages).observe(pageList[0].parentNode, {
        childList: true,
      });
    }

    var keys = (body.getAttribute("data-odr-keyboard") || "").split(" ");
    if (single && keys.indexOf("navigation") !== -1) {
      document.addEventListener("keydown", function (event) {
        var target = event.target;
        if (
          event.defaultPrevented ||
          event.altKey ||
          event.ctrlKey ||
          event.metaKey ||
          event.shiftKey ||
          currentPage === null ||
          (target !== null &&
            (target.isContentEditable ||
              /^(INPUT|TEXTAREA|SELECT)$/.test(target.nodeName)))
        ) {
          return;
        }
        var index = pageIndex(currentPage);
        var next;
        switch (event.key) {
          case "ArrowRight":
          case "PageDown":
            next = index + 1;
            break;
          case "ArrowLeft":
          case "PageUp":
            next = index - 1;
            break;
          case "Home":
            next = 0;
            break;
          case "End":
            next = paginating() ? Number.MAX_SAFE_INTEGER : pageList.length - 1;
            break;
          default:
            return;
        }
        if (odr.setPage(next)) {
          event.preventDefault();
        }
      });
    }
  }

  odr.getPageCount = function () {
    return pageList.length;
  };

  // The shown page under `single`, the one at the top of the viewport under
  // `continuous`; null without pages.
  odr.getPage = function () {
    var page = single ? currentPage : readPage();
    return page === null ? null : pageIndex(page);
  };

  // False for an index that names no page. A page that text pagination has yet
  // to reach is turned to once it is there, and the last one if the text ends
  // before.
  odr.setPage = function (index) {
    if (typeof index !== "number" || index !== Math.floor(index) || index < 0) {
      return false;
    }
    var page = pageList[index];
    if (page === undefined) {
      if (!paginating()) {
        return false;
      }
      endSeek();
      if (single) {
        want(index);
      } else {
        seekTo({ page: index }, null, defaultTimeout, null);
      }
      return true;
    }
    endSeek();
    if (wantedPage !== null) {
      want(null);
    }
    turnTo(page, true);
    return true;
  };

  // The reading position (`reading-position.md`).

  // The one to go to while `setPosition` is at it.
  var seeking = null;

  // A pixel more than `topPage` allows for would skip a line of small text.
  function reaches(box) {
    return box.height > 0 && box.bottom > 2;
  }

  // What has no text of its own and counts as one character.
  function isAtom(node) {
    return /^(BR|IMG|VIDEO|AUDIO|CANVAS|OBJECT|svg)$/.test(node.nodeName);
  }

  function skips(node) {
    return node.nodeType === Node.TEXT_NODE
      ? /^\s*\n\s*$/.test(node.nodeValue)
      : /^(SCRIPT|STYLE|TEMPLATE)$/.test(node.nodeName);
  }

  // A chunk of a text file that has not loaded, which states its length.
  function isUnloaded(node) {
    return (
      node.nodeType === Node.ELEMENT_NODE &&
      node.hasAttribute("data-odr-chunk-src") &&
      node.hasAttribute("data-odr-chunk-length")
    );
  }

  function sizeOf(leaf) {
    return leaf.nodeType === Node.TEXT_NODE
      ? leaf.length
      : isUnloaded(leaf)
        ? Number(leaf.getAttribute("data-odr-chunk-length"))
        : 1;
  }

  // Calls @p visit with the text nodes, atoms and unloaded chunks under
  // @p element in order, until it answers true.
  function eachLeaf(element, visit) {
    var walk = document.createTreeWalker(
      element,
      NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT,
      {
        acceptNode: function (node) {
          if (
            skips(node) ||
            (node.parentNode !== element && isAtom(node.parentNode))
          ) {
            return NodeFilter.FILTER_REJECT;
          }
          return node.nodeType === Node.TEXT_NODE ||
            isAtom(node) ||
            isUnloaded(node)
            ? NodeFilter.FILTER_ACCEPT
            : NodeFilter.FILTER_SKIP;
        },
      },
    );
    while (walk.nextNode() !== null) {
      if (visit(walk.currentNode)) {
        return;
      }
    }
  }

  function textLength(element) {
    var length = 0;
    eachLeaf(element, function (leaf) {
      length += sizeOf(leaf);
    });
    return length;
  }

  // The blocks of the text this view shows, in order, or null in a view of
  // pages. Those of a text document are the ones `pagination.js` lays out.
  function textBlocks() {
    var original = document.querySelector(".odr-pagination-original");
    if (original === null) {
      var plain = document.querySelector(".odr-text-body, .odr-xml");
      return plain === null ? null : [plain];
    }
    var blocks = [];
    original
      .querySelectorAll(".odr-text-flow, .odr-page-inner")
      .forEach(function (container) {
        var content =
          container.querySelector(":scope > .odr-page-body") || container;
        Array.prototype.forEach.call(content.children, function (child) {
          if (
            !skips(child) &&
            !child.matches(".odr-page-header, .odr-page-footer")
          ) {
            blocks.push(child);
          }
        });
      });
    return blocks;
  }

  // The box of the character of @p leaf at @p offset, or of the atom it is.
  function leafBox(leaf, offset) {
    if (leaf.nodeType !== Node.TEXT_NODE) {
      return boxOf(leaf);
    }
    var range = document.createRange();
    range.setStart(leaf, offset);
    range.setEnd(leaf, Math.min(leaf.length, offset + 1));
    return boxOf(range);
  }

  // The first leaf under @p element that reaches into the viewport, and the
  // first character of it that does.
  function topLeaf(element) {
    for (var node = element.firstChild; node; node = node.nextSibling) {
      if (skips(node)) {
        continue;
      }
      var range = document.createRange();
      if (node.nodeType === Node.TEXT_NODE) {
        range.selectNodeContents(node);
        if (!reaches(boxOf(range))) {
          continue;
        }
        var low = 0;
        var high = node.length - 1;
        while (low < high) {
          var middle = (low + high) >> 1;
          range.setStart(node, 0);
          range.setEnd(node, middle + 1);
          if (reaches(boxOf(range))) {
            high = middle;
          } else {
            low = middle + 1;
          }
        }
        return { leaf: node, offset: low };
      }
      if (node.nodeType !== Node.ELEMENT_NODE) {
        continue;
      }
      var box = boxOf(node);
      if (box.height > 0 && !reaches(box)) {
        continue;
      }
      if (isUnloaded(node) && box.height > 0) {
        var above = Math.max(0, -box.top) / box.height;
        return { leaf: node, offset: Math.floor(above * sizeOf(node)) };
      }
      if (isAtom(node)) {
        if (box.height > 0) {
          return { leaf: node, offset: 0 };
        }
        continue;
      }
      var found = topLeaf(node);
      if (found !== null) {
        return found;
      }
    }
    return null;
  }

  // The elements that show the text from the top of the viewport on: the
  // blocks themselves, or under pagination what it shows of them.
  function shownBlocks(blocks) {
    if (!odr.documentView || !odr.documentView.active()) {
      return blocks;
    }
    var page = single ? currentPage : topPage();
    var from = page === null ? pageList.length : pageIndex(page);
    var shown = [];
    for (var i = from; i < (single ? from + 1 : pageList.length); ++i) {
      var content = pageList[i].querySelector(".odr-pagination-body");
      shown.push.apply(shown, content === null ? [] : content.children);
    }
    paginationRoot
      .querySelectorAll(".odr-pagination-pending > *")
      .forEach(function (chunk) {
        shown.push.apply(shown, chunk.children);
      });
    return shown;
  }

  function textPosition(blocks) {
    var shown = shownBlocks(blocks);
    for (var i = 0; i < shown.length; ++i) {
      var box = boxOf(shown[i]);
      if (
        (box.height > 0 && !reaches(box)) ||
        // a frame on the page, which is out of the order of the text
        /^(absolute|fixed)$/.test(getComputedStyle(shown[i]).position)
      ) {
        continue;
      }
      var top = topLeaf(shown[i]);
      if (top === null) {
        continue;
      }
      var mapped = blocks === shown ? null : odr.documentView.mapping(shown[i]);
      var source = mapped ? mapped.source : shown[i];
      var text = (mapped ? mapped.start : 0) + top.offset;
      eachLeaf(shown[i], function (leaf) {
        if (leaf === top.leaf) {
          return true;
        }
        text += sizeOf(leaf);
      });
      for (var j = 0; j < blocks.length && blocks[j] !== source; ++j) {
        text += textLength(blocks[j]);
      }
      if (isUnloaded(top.leaf)) {
        return { text: text, y: 0 };
      }
      var line = leafBox(top.leaf, top.offset);
      return {
        text: text,
        y: line.height ? (aloneAbove() - line.top) / line.height : 0,
      };
    }
    // below all of it
    var length = blocks.reduce(function (sum, block) {
      return sum + textLength(block);
    }, 0);
    return { text: length, y: 0 };
  }

  // The box a place on @p page is a fraction of. That of a sheet is its rows,
  // as the empty grid around them grows with the view.
  function placeBox(page) {
    var rows = page.querySelectorAll(".odr-sheet-rows");
    if (rows.length === 0) {
      return boxOf(page);
    }
    var first = boxOf(rows[0]);
    return {
      left: first.left,
      top: first.top,
      width: first.width,
      height: boxOf(rows[rows.length - 1]).bottom - first.top,
    };
  }

  // Where the reader is, for `setPosition` in this or another render of the
  // same file. `{text, y}` in a text, `{page, x, y}` in a view of pages.
  odr.getPosition = function () {
    if (seeking !== null) {
      return Object.assign({}, seeking.position);
    }
    var blocks = textBlocks();
    if (blocks !== null) {
      return textPosition(blocks);
    }
    var page = single ? currentPage : readPage();
    if (page === null && pageList.length > 0) {
      page = pageList[pageList.length - 1];
    }
    var box = placeBox(page || body);
    return {
      page: page === null ? 0 : pageIndex(page),
      x: box.width ? -box.left / box.width : 0,
      y: box.height ? (aloneAbove() - box.top) / box.height : 0,
    };
  };

  // The leaf under @p element the character @p offset is in, the last one for
  // an offset past the end.
  function leafAt(element, offset) {
    var found = null;
    eachLeaf(element, function (leaf) {
      found = { leaf: leaf, offset: Math.min(offset, sizeOf(leaf) - 1) };
      offset -= sizeOf(leaf);
      return offset < 0;
    });
    return found;
  }

  // The index in @p blocks of the one the text position @p text is in, and the
  // offset in it.
  function blockAt(blocks, text) {
    var last = null;
    for (var i = 0; i < blocks.length; ++i) {
      var length = textLength(blocks[i]);
      if (length > 0) {
        if (text < length) {
          return { blocks: blocks, index: i, offset: text };
        }
        last = { blocks: blocks, index: i, offset: length - 1 };
      }
      text -= length;
    }
    return last;
  }

  // Where the line at @p offset of @p block is, as what `restore` takes, with
  // @p y of it above the viewport; null while it is not laid out, undefined
  // where nothing from there on in the block shows.
  function placeInBlock(block, offset, y) {
    var element = block;
    if (odr.documentView && odr.documentView.active()) {
      element = odr.documentView.reach(block, offset);
      if (element === null) {
        return null;
      }
      offset -= odr.documentView.mapping(element).start;
    }
    var at = leafAt(element, offset);
    if (at === null) {
      return undefined;
    }
    var leaf = at.leaf;
    showElement(leaf.nodeType === Node.TEXT_NODE ? leaf.parentElement : leaf);
    if (isUnloaded(leaf)) {
      // it goes on once the chunk is filled
      return null;
    }
    var line = leafBox(leaf, at.offset);
    if (line.height === 0) {
      // collapsed white space, hidden or folded
      var passed = false;
      eachLeaf(element, function (next) {
        if (passed) {
          leaf = next;
          line = leafBox(leaf, 0);
        }
        passed = passed || next === at.leaf;
        return line.height > 0;
      });
      if (line.height === 0) {
        return undefined;
      }
    }
    // the closest box, as what is above it may yet change its height
    var holder = leaf.nodeType === Node.TEXT_NODE ? leaf.parentElement : leaf;
    var box = boxOf(holder);
    if (box.height === 0) {
      holder = element;
      box = boxOf(holder);
    }
    // what was above the line elsewhere must not push it out of sight here
    var into = Math.max(
      y * line.height,
      -Math.min(
        window.innerHeight / 2,
        Math.max(0, window.innerHeight - line.height),
      ),
    );
    return {
      element: holder,
      x: null,
      y: 0,
      top: false,
      intoX: 0,
      intoY: box.height ? (line.top + into - box.top) / box.height : 0,
    };
  }

  // The same for @p place, or for the next block that shows, else the one
  // before.
  function placeOfText(place) {
    var blocks = place.blocks;
    var found = placeInBlock(blocks[place.index], place.offset, place.y);
    for (
      var i = place.index + 1;
      found === undefined && i < blocks.length;
      ++i
    ) {
      found = placeInBlock(blocks[i], 0, 0);
    }
    for (i = place.index - 1; found === undefined && i >= 0; --i) {
      found = placeInBlock(blocks[i], 0, 0);
    }
    return found === undefined ? null : found;
  }

  function placeOfPage(position) {
    var page = pageList[position.page];
    if (page === undefined && paginating()) {
      if (wantedPage !== position.page) {
        want(position.page);
      }
      return null;
    }
    page = page || pageList[pageList.length - 1] || null;
    if (page !== null) {
      showElement(page);
    }
    var element = page || body;
    var target = {
      element: element,
      x: position.x === undefined ? null : 0,
      y: 0,
      top: false,
      intoX: position.x || 0,
      intoY: position.y || 0,
    };
    var rows = element.querySelectorAll(".odr-sheet-rows");
    if (position.y === undefined || rows.length === 0) {
      return target;
    }
    // the rows at the place, as those above may yet change their height
    var whole = placeBox(element);
    var top = whole.top + position.y * whole.height;
    var i = 0;
    while (i < rows.length - 1 && boxOf(rows[i]).bottom <= top) {
      ++i;
    }
    showElement(rows[i]);
    var box = boxOf(rows[i]);
    target.element = rows[i];
    target.intoY = box.height ? (top - box.top) / box.height : 0;
    return target;
  }

  function seek() {
    var target = seeking.place
      ? placeOfText(seeking.place)
      : placeOfPage(seeking.position);
    if (target === null) {
      return;
    }
    seeking.reached = true;
    held = target;
    settle(target);
  }

  function endSeek() {
    if (seeking === null) {
      return;
    }
    var ended = seeking;
    seeking = null;
    clearTimeout(ended.timer);
    if (wantedPage !== null && !ended.place) {
      want(null);
    }
    if (ended.place && odr.documentView && odr.documentView.active()) {
      odr.documentView.reach(null);
    }
    if (ended.resolve === null) {
      return;
    }
    ended.resolve(ended.reached);
    if (typeof odr.onPositionReached === "function") {
      odr.onPositionReached({ reached: ended.reached });
    }
  }

  // Goes to @p position, and to @p place in the text if it is one. A null
  // @p resolve holds it without a word to the host.
  function startSeek(position, place, limit, resolve) {
    seeking = {
      position: Object.assign({}, position),
      place: place,
      reached: false,
      resolve: resolve,
      timer: setTimeout(endSeek, limit),
    };
  }

  // Pagination lays the text out anew over several frames, and a scroll offset
  // is another place until it is done.
  document.addEventListener("odr-pagination-leave", function () {
    if (wantedPage !== null) {
      // the reader is on the way to another page
      return;
    }
    var top = window.scrollY <= 0 && (!single || currentIndex === 0);
    var blocks = seeking === null && !top ? textBlocks() : null;
    if (blocks === null) {
      return;
    }
    var position = textPosition(blocks);
    var place = blockAt(blocks, position.text);
    if (place !== null) {
      place.y = position.y;
      startSeek(position, place, defaultTimeout, null);
    }
  });

  // The page stood still at the place. A font that arrives lays it out anew.
  function settled() {
    if (seeking === null || !seeking.reached) {
      return;
    }
    if (document.fonts && document.fonts.status === "loading") {
      var waiting = seeking;
      document.fonts.ready.then(function () {
        if (seeking === waiting) {
          seek();
        }
      });
      return;
    }
    endSeek();
  }

  // a chunk of the text, the one gone to or one above it
  document.addEventListener("odr-chunk-filled", function () {
    if (seeking !== null && seeking.place) {
      seek();
    }
  });

  function isFraction(value) {
    return (
      value === undefined || (typeof value === "number" && isFinite(value))
    );
  }

  // Goes to what `getPosition` answered, once it is laid out, and holds it
  // until the page stands still or the reader does anything. Resolves whether
  // it got there, at the latest after `timeout` milliseconds (30000).
  odr.setPosition = function (position, options) {
    endSeek();
    function whole(value) {
      return typeof value === "number" && value >= 0 && value % 1 === 0;
    }
    var place = null;
    var valid = !!position && isFraction(position.x) && isFraction(position.y);
    if (valid && position.text !== undefined) {
      var blocks = whole(position.text) ? textBlocks() : null;
      place = blocks && blockAt(blocks, position.text);
      valid = place !== null;
    } else {
      valid = valid && whole(position.page);
    }
    if (!valid) {
      if (typeof odr.onPositionReached === "function") {
        odr.onPositionReached({ reached: false });
      }
      return Promise.resolve(false);
    }
    if (place !== null) {
      place.y = position.y || 0;
    }
    return new Promise(function (resolve) {
      seekTo(position, place, timeLimit(options), resolve);
    });
  };

  // Goes to @p position, at @p place where it is in the text, and keeps at it
  // until the page has brought it; @p resolve learns how that went, if given.
  function seekTo(position, place, limit, resolve) {
    taken();
    if (wantedPage !== null) {
      want(null);
    }
    startSeek(position, place, limit, resolve);
    seek();
  }

  /// Goes to @p target once text pagination has laid it out; false where it is
  /// on a page, or the text is not paginated.
  function seekPending(target) {
    var shown = target.closest(".odr-pagination-pending [data-odr-fragment]");
    if (shown === null) {
      return false;
    }
    var mapped = odr.documentView.mapping(shown);
    var blocks = textBlocks();
    var index = blocks.indexOf(mapped.source);
    var offset = mapped.start + odr.documentView.offsetIn(shown, target, 0);
    var text = offset;
    for (var i = 0; i < index; ++i) {
      text += textLength(blocks[i]);
    }
    seekTo(
      { text: text, y: 0 },
      { blocks: blocks, index: index, offset: offset, y: 0 },
      defaultTimeout,
      null,
    );
    return true;
  }

  function withoutHash(url) {
    return url.split("#")[0];
  }

  // The element @p hash names, as written or percent-encoded.
  function hashedElement(hash) {
    var id = hash.slice(1);
    var element = document.getElementById(id);
    if (element === null) {
      try {
        element = document.getElementById(decodeURIComponent(id));
      } catch (e) {
        // a `%` that encodes nothing
      }
    }
    return element;
  }

  // On the document, as a chunk and a page box bring links later.
  document.addEventListener("click", function (event) {
    var link = event.target.closest('a[href^="#"]');
    if (link === null || event.defaultPrevented) {
      return;
    }
    // a click places the caret, or selects the cell
    if (odr.editing && odr.editing.isEnabled()) {
      event.preventDefault();
      return;
    }
    if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) {
      return;
    }
    var hash = link.getAttribute("href");
    var target = hashedElement(hash);
    var index = hashedPage(hash);
    endSeek();
    var pending = false;
    if (target !== null) {
      odr.chunks.show(target);
      pending = seekPending(target);
    }
    // An `about:srcdoc` frame resolves the link against the page that embeds
    // it, and following it would replace the document.
    if (withoutHash(document.baseURI) === withoutHash(document.URL)) {
      return;
    }
    event.preventDefault();
    if (pending) {
      return;
    }
    if (target !== null) {
      target.scrollIntoView({ block: "start", inline: "nearest" });
      remember();
    } else if (index !== null) {
      odr.setPage(index);
    }
  });

  var gestures = [
    "format",
    "toggle",
    "shiftIndent",
    "insertTextBox",
    "insertImage",
    "setTool",
    "insertComment",
    "insertTable",
    "removeTable",
    "insertTableRow",
    "removeTableRow",
    "insertTableColumn",
    "removeTableColumn",
    "insertSlide",
    "removeSlide",
    "moveSlide",
    "insertRows",
    "deleteRows",
    "insertColumns",
    "deleteColumns",
    "insertSheet",
    "removeSheet",
    "moveSheet",
  ];

  // What this page offers, so a host shows no control it has no use for.
  // `editing` is null in a render without it; `editable` is false where the
  // document refuses edits. `gestures` names the calls of `odr.editing` that
  // the document takes, `formats` the keys of its `format`.
  odr.getCapabilities = function () {
    var stated = body.getAttribute("data-odr-editable");
    var editing = null;
    if (odr.editing && stated !== null) {
      editing = {
        editable: stated === "true",
        scope: odr.editing.scope(),
        gestures: gestures.filter(odr.editing.supports),
        formats: odr.editing.formats(),
      };
    }
    return {
      editing: editing,
      annotation: odr.annotation !== undefined,
      // a text has them while it is paginated
      pages:
        pageList.length > 0 ||
        (odr.pagination !== undefined && odr.pagination.getState().enabled),
      pagination: odr.pagination !== undefined,
      presentation: odr.presentation !== undefined,
      sheets: odr.sheets !== undefined && odr.sheets.length > 0,
      search: typeof odr.search === "function",
      readAloud: odr.readAloud !== undefined,
      textScale: typeof odr.setTextScale === "function",
    };
  };

  // under `continuous`, a page that pagination has yet to reach
  if (!single && pageList.length === 0 && paginating()) {
    var hashed = hashedIndex(window.location.hash);
    if (hashed !== null && hashed > 0) {
      odr.setPage(hashed);
    }
  }

  // once the scripts after this one have run
  function ready() {
    if (typeof odr.onReady === "function") {
      odr.onReady(odr.getCapabilities());
    }
  }
  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", ready);
  } else {
    setTimeout(ready, 0);
  }
})();
