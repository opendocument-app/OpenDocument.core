// A slide show of the view's slides; see docs/design/presentation-mode.md.
// The shown slide is a copy in an overlay outside the body, so the view, its
// zoom, edits and selection stay as they are.
(function () {
  "use strict";
  var odr = (window.odr = window.odr || {});
  var pages = document.getElementsByClassName("odr-page");

  var overlay = null;
  var shown = null;
  var index = -1;
  var showing = null;
  var overflow = "";

  function shows(i) {
    return pages[i] !== undefined && !pages[i].hasAttribute("data-odr-hidden");
  }

  // The slide a show reaches from @p i going @p direction, @p i itself if it
  // is not hidden; -1 past either end.
  function reach(i, direction) {
    while (pages[i] !== undefined && !shows(i)) i += direction;
    return pages[i] === undefined ? -1 : i;
  }

  function state() {
    return overlay === null
      ? null
      : { running: true, slide: index, step: 0, steps: 0 };
  }

  function changed() {
    if (typeof odr.onPresentationChange === "function")
      odr.onPresentationChange(state() || { running: false });
  }

  function fit() {
    if (shown === null) return;
    var scale = Math.min(
      window.innerWidth / shown.offsetWidth,
      window.innerHeight / shown.offsetHeight,
    );
    shown.style.transform = "translate(-50%,-50%) scale(" + scale + ")";
  }

  // A copy of @p page that no script of the view takes for one of its own.
  function copy(page) {
    var clone = page.cloneNode(true);
    clone.classList.remove("odr-page", "odr-page-current", "odr-chunk");
    clone.removeAttribute("data-odr-page");
    var editable = clone.querySelectorAll("[contenteditable]");
    for (var i = 0; i < editable.length; ++i)
      editable[i].removeAttribute("contenteditable");
    clone.style.position = "absolute";
    clone.style.left = "50%";
    clone.style.top = "50%";
    clone.style.margin = "0";
    clone.style.transformOrigin = "center";
    return clone;
  }

  function show(i) {
    index = i;
    var page = pages[i];
    // the view follows, so stopping leaves it at the slide shown last
    if (typeof odr.setPage === "function") odr.setPage(i);
    var token = (showing = {});
    var ready =
      odr.chunks && typeof odr.chunks.load === "function"
        ? odr.chunks.load(page)
        : Promise.resolve();
    return ready
      .catch(function () {})
      .then(function () {
        if (showing !== token || overlay === null) return;
        shown = copy(page);
        overlay.textContent = "";
        overlay.appendChild(shown);
        fit();
        changed();
      });
  }

  function step(direction) {
    if (overlay === null) return false;
    var next = reach(index + direction, direction);
    if (next < 0) return false;
    show(next);
    return true;
  }

  function onKey(event) {
    if (overlay === null || event.altKey || event.ctrlKey || event.metaKey)
      return;
    var handled = true;
    switch (event.key) {
      case "ArrowRight":
      case "ArrowDown":
      case "PageDown":
      case " ":
      case "Enter":
        step(1);
        break;
      case "ArrowLeft":
      case "ArrowUp":
      case "PageUp":
      case "Backspace":
        step(-1);
        break;
      case "Home":
        if (reach(0, 1) >= 0) show(reach(0, 1));
        break;
      case "End":
        if (reach(pages.length - 1, -1) >= 0) show(reach(pages.length - 1, -1));
        break;
      case "Escape":
        odr.presentation.stop();
        break;
      default:
        handled = false;
    }
    if (handled) {
      event.preventDefault();
      event.stopImmediatePropagation();
    }
  }

  // A tap on the left third goes back, anywhere else forward; a swipe goes
  // the way it is drawn.
  var down = null;
  function onDown(event) {
    down = { x: event.clientX, y: event.clientY };
  }
  function onUp(event) {
    if (down === null) return;
    var dx = event.clientX - down.x;
    var dy = event.clientY - down.y;
    down = null;
    if (Math.abs(dx) > 40 && Math.abs(dx) > Math.abs(dy)) {
      step(dx < 0 ? 1 : -1);
    } else if (Math.abs(dx) < 10 && Math.abs(dy) < 10) {
      step(event.clientX < window.innerWidth / 3 ? -1 : 1);
    }
  }

  odr.presentation = {
    // Shows slide @p start, the current page if none, or the next one a show
    // does not skip. False for a view without slides to show.
    start: function (start) {
      var from =
        typeof start === "number" ? start : odr.getPage ? odr.getPage() : 0;
      var first = reach(from === null ? 0 : from, 1);
      if (first < 0) first = reach(pages.length - 1, -1);
      if (first < 0) return false;
      if (overlay === null) {
        overlay = document.createElement("div");
        overlay.className = "odr-presentation";
        overlay.setAttribute(
          "style",
          "position:fixed;inset:0;z-index:2147483647;overflow:hidden;" +
            "background:#000;user-select:none;-webkit-user-select:none;" +
            "touch-action:none",
        );
        overlay.addEventListener("pointerdown", onDown);
        overlay.addEventListener("pointerup", onUp);
        document.documentElement.appendChild(overlay);
        overflow = document.documentElement.style.overflow;
        document.documentElement.style.overflow = "hidden";
        document.body.setAttribute("data-odr-presenting", "");
        window.addEventListener("keydown", onKey, true);
        window.addEventListener("resize", fit);
      }
      show(first);
      return true;
    },
    stop: function () {
      if (overlay === null) return false;
      window.removeEventListener("keydown", onKey, true);
      window.removeEventListener("resize", fit);
      overlay.remove();
      overlay = shown = showing = null;
      document.documentElement.style.overflow = overflow;
      document.body.removeAttribute("data-odr-presenting");
      changed();
      return true;
    },
    next: function () {
      return step(1);
    },
    previous: function () {
      return step(-1);
    },
    state: state,
  };
})();
