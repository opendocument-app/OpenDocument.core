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
  // the shown slide's builds: how many clicks they take, how many are played,
  // and each target with its list
  var steps = 0;
  var stepped = 0;
  var builds = [];
  // the seconds after which the shown slide goes on by itself, or null
  var advance = null;

  // @p playing is how long the builds of the step take, which go first.
  function arm(playing) {
    if (advance !== null)
      timer = setTimeout(
        function () {
          step(1);
        },
        Math.max(advance, playing) * 1000,
      );
  }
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
      : { running: true, slide: index, step: stepped, steps: steps };
  }

  function changed() {
    if (typeof odr.onPresentationChange === "function")
      odr.onPresentationChange(state() || { running: false });
  }

  // The slide's box, fitted to the window and centred; each shown slide is a
  // layer in it, which a transition moves.
  var screen = null;
  var current = null;
  var timer = null;

  function fit() {
    if (shown === null) return;
    var width = shown.offsetWidth;
    var height = shown.offsetHeight;
    var scale = Math.min(
      window.innerWidth / width,
      window.innerHeight / height,
    );
    screen.style.width = width * scale + "px";
    screen.style.height = height * scale + "px";
    var layers = screen.children;
    for (var i = 0; i < layers.length; ++i)
      layers[i].firstChild.style.transform = "scale(" + scale + ")";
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
    clone.style.left = "0";
    clone.style.top = "0";
    clone.style.margin = "0";
    clone.style.transformOrigin = "0 0";
    var layer = document.createElement("div");
    layer.setAttribute(
      "style",
      "position:absolute;top:0;right:0;bottom:0;left:0;overflow:hidden",
    );
    layer.appendChild(clone);
    return layer;
  }

  function transitionOf(page) {
    try {
      return JSON.parse(page.getAttribute("data-odr-transition"));
    } catch (e) {
      return null;
    }
  }

  var offsets = {
    left: ["-100%", "0"],
    right: ["100%", "0"],
    up: ["0", "-100%"],
    down: ["0", "100%"],
  };
  // what a wipe has not uncovered yet, as it moves each way
  var wipes = {
    left: "inset(0 0 0 100%)",
    right: "inset(0 100% 0 0)",
    up: "inset(100% 0 0 0)",
    down: "inset(0 0 100% 0)",
  };

  // What plays now. Chrome before 84, which Android 8 to 11 ship, has neither
  // `getAnimations` nor `finished`.
  var playing = [];

  // Resolves once the animation ends, or is ended.
  function animate(element, keyframes, timing) {
    var animation = element.animate(keyframes, timing);
    playing.push(animation);
    return new Promise(function (resolve) {
      animation.onfinish = animation.oncancel = function () {
        var i = playing.indexOf(animation);
        if (i >= 0) playing.splice(i, 1);
        resolve();
      };
    });
  }

  // Plays @p transition from the layer @p from to @p to; resolves at its end.
  function play(transition, from, to) {
    var timing = {
      duration: transition.duration * 1000,
      easing: "ease-in-out",
    };
    var to_ = offsets[transition.direction] || offsets.left;
    var shift = "translate(" + to_[0] + "," + to_[1] + ")";
    var back = "translate(" + negate(to_[0]) + "," + negate(to_[1]) + ")";
    var ends = [];
    function move(layer, keyframes) {
      ends.push(animate(layer, keyframes, timing));
    }
    switch (transition.effect) {
      case "fade":
        move(to, [{ opacity: 0 }, { opacity: 1 }]);
        break;
      case "push":
        move(to, [{ transform: back }, { transform: "none" }]);
        move(from, [{ transform: "none" }, { transform: shift }]);
        break;
      case "cover":
        move(to, [{ transform: back }, { transform: "none" }]);
        break;
      case "uncover":
        screen.appendChild(from);
        move(from, [{ transform: "none" }, { transform: shift }]);
        break;
      case "wipe":
        move(to, [
          { clipPath: wipes[transition.direction] || wipes.left },
          { clipPath: "inset(0)" },
        ]);
        break;
      case "split":
        move(to, [
          { clipPath: "inset(0 50% 0 50%)" },
          { clipPath: "inset(0)" },
        ]);
        break;
      case "zoom":
        move(to, [
          { transform: "scale(0)", opacity: 0 },
          { transform: "none", opacity: 1 },
        ]);
        break;
    }
    return Promise.all(ends);
  }

  function negate(offset) {
    return offset === "0"
      ? "0"
      : offset.charAt(0) === "-"
        ? offset.slice(1)
        : "-" + offset;
  }

  // Ends what the last slide still plays, so a quick step does not wait, and
  // leaves only its layer.
  function settle() {
    clearTimeout(timer);
    timer = null;
    if (screen === null) return;
    playing.splice(0).forEach(function (animation) {
      animation.finish();
    });
    Array.prototype.slice.call(screen.children).forEach(function (layer) {
      if (layer !== current) layer.remove();
    });
  }

  function still() {
    return window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  }

  function buildsOf(layer) {
    return Array.prototype.map.call(
      layer.querySelectorAll("[data-odr-animation]"),
      function (target) {
        var list = [];
        try {
          list = JSON.parse(target.getAttribute("data-odr-animation"));
        } catch (e) {}
        return { target: target, list: list };
      },
    );
  }

  // Shows each target as it is once step @p last has played; -1 is before
  // the slide's own builds.
  function arrange(last) {
    builds.forEach(function (build) {
      var visible = null;
      build.list.forEach(function (animation) {
        if (animation.kind === "emphasis") return;
        if (visible === null) visible = animation.kind !== "entrance";
        if (animation.step <= last) visible = animation.kind === "entrance";
      });
      build.target.style.visibility = visible === false ? "hidden" : "";
    });
  }

  var opposite = { left: "right", right: "left", up: "down", down: "up" };

  // The keyframes that bring a target in by @p effect going @p direction.
  function entrance(effect, direction) {
    var width = shown.offsetWidth;
    var height = shown.offsetHeight;
    var away = {
      left: width + "px 0",
      right: -width + "px 0",
      up: "0 " + height + "px",
      down: "0 " + -height + "px",
    };
    switch (effect) {
      case "fade":
        return [{ opacity: 0 }, { opacity: 1 }];
      case "fly":
        return [
          { translate: away[direction] || away.up },
          { translate: "0 0" },
        ];
      case "wipe":
        return [
          { clipPath: wipes[direction] || wipes.right },
          { clipPath: "inset(0)" },
        ];
      case "split":
        return [{ clipPath: "inset(0 50% 0 50%)" }, { clipPath: "inset(0)" }];
      case "zoom":
        return [{ scale: "0" }, { scale: "1" }];
    }
    return null;
  }

  // Plays the builds of step @p n, and leaves the slide as it is after it.
  // Answers the seconds they take.
  function build(n) {
    var seconds = 0;
    arrange(n);
    if (still()) return seconds;
    builds.forEach(function (build) {
      build.list.forEach(function (animation) {
        if (animation.step !== n || animation.kind === "emphasis") return;
        var exit = animation.kind === "exit";
        var keyframes = entrance(
          animation.effect,
          exit ? opposite[animation.direction] : animation.direction,
        );
        if (keyframes === null) {
          keyframes = [{ visibility: "hidden" }, { visibility: "visible" }];
        } else {
          keyframes.forEach(function (keyframe) {
            keyframe.visibility = "visible";
          });
        }
        if (exit) keyframes.reverse();
        seconds = Math.max(seconds, animation.delay + animation.duration);
        animate(build.target, keyframes, {
          duration: Math.max(animation.duration * 1000, 1),
          delay: animation.delay * 1000,
          easing: "ease-out",
          // an entrance waits unseen for its delay, an exit seen
          fill: "backwards",
        });
      });
    });
    return seconds;
  }

  // Shows slide @p i; going on, with the transition it comes in by, else, at
  // its end, every build played.
  function show(i, forward, end) {
    settle();
    index = i;
    steps = stepped = 0;
    builds = [];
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
        settle();
        var from = current;
        var to = (current = copy(page));
        shown = to.firstChild;
        builds = buildsOf(to);
        steps = Number(page.getAttribute("data-odr-steps")) || 0;
        stepped = end ? steps : 0;
        arrange(end ? steps : -1);
        screen.appendChild(to);
        fit();
        changed();
        var transition = transitionOf(page);
        advance =
          transition !== null && typeof transition.after === "number"
            ? transition.after
            : null;
        var played =
          forward && from !== null && transition !== null && !still()
            ? play(transition, from, to)
            : Promise.resolve();
        return played.then(function () {
          if (showing !== token || overlay === null) return;
          settle();
          arm(end ? 0 : build(0));
        });
      });
  }

  // A build on or back, else the next or the last slide, which going back
  // shows with its builds played.
  function step(direction) {
    if (overlay === null) return false;
    var to = stepped + direction;
    if (to >= 0 && to <= steps) {
      // A transition finishing now must not replay step 0 over this step.
      showing = {};
      settle();
      stepped = to;
      if (direction > 0) {
        arm(build(to));
      } else arrange(to);
      changed();
      return true;
    }
    var next = reach(index + direction, direction);
    if (next < 0) return false;
    show(next, direction > 0, direction < 0);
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
    if (handled) swallow(event);
  }

  // Typing would edit the view behind the show, where its caret still is. A
  // composition cannot be stopped, so the editor has to hear of it.
  function onInput(event) {
    if (event.cancelable) swallow(event);
  }

  function swallow(event) {
    event.preventDefault();
    event.stopImmediatePropagation();
  }

  // A tap on the left third goes back, anywhere else forward; a swipe goes
  // the way it is drawn.
  var down = null;
  function onDown(event) {
    if (event.button !== 0 || !event.isPrimary) return;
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
          "position:fixed;top:0;right:0;bottom:0;left:0;z-index:2147483647;" +
            "overflow:hidden;" +
            "background:#000!important;user-select:none;-webkit-user-select:none;" +
            "touch-action:none",
        );
        screen = document.createElement("div");
        screen.setAttribute(
          "style",
          "position:absolute;left:50%;top:50%;transform:translate(-50%,-50%);" +
            "overflow:hidden",
        );
        overlay.appendChild(screen);
        overlay.addEventListener("pointerdown", onDown);
        overlay.addEventListener("pointerup", onUp);
        document.documentElement.appendChild(overlay);
        overflow = document.documentElement.style.overflow;
        document.documentElement.style.overflow = "hidden";
        document.body.setAttribute("data-odr-presenting", "");
        window.addEventListener("keydown", onKey, true);
        window.addEventListener("beforeinput", onInput, true);
        window.addEventListener("resize", fit);
      }
      show(first);
      return true;
    },
    stop: function () {
      if (overlay === null) return false;
      settle();
      window.removeEventListener("keydown", onKey, true);
      window.removeEventListener("beforeinput", onInput, true);
      window.removeEventListener("resize", fit);
      overlay.remove();
      overlay = screen = current = shown = showing = null;
      document.documentElement.style.overflow = overflow;
      document.body.removeAttribute("data-odr-presenting");
      // the overlay hid the place from the view, which loses it in a resize
      if (typeof odr.setPage === "function") odr.setPage(index);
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
