// The report the check pages print, and the summary line to read at a glance,
// with what a page of any kind needs to drive an editor and wait for it.
(function () {
  "use strict";

  var style = document.createElement("style");
  style.textContent =
    "#report{font:13px/1.6 monospace;margin:16px}" +
    "#report .pass::before{content:'PASS ';color:#2a7}" +
    "#report .fail::before{content:'FAIL ';color:#c33}" +
    "#report .note{margin-top:12px;color:#666}" +
    "#summary{font:600 13px/1.6 monospace;margin:0 0 8px}";
  document.head.appendChild(style);

  var report = document.getElementById("report");
  var failed = 0;
  var total = 0;
  var summary = null;

  // Written on every check, not once on load: a page whose last checks wait
  // for a timer or an observer still gets counted.
  function retally() {
    if (summary === null) {
      summary = document.createElement("div");
      summary.id = "summary";
      // inside the report, so a page that puts it in a panel of its own keeps
      // the two together
      report.insertBefore(summary, report.firstChild);
    }
    summary.textContent = total + " checks, " + failed + " failed";
    summary.style.color = failed === 0 ? "#2a7" : "#c33";
  }

  // A throw in an event listener does not stop the script that dispatched it,
  // so a page can pass over a live exception. The error is the finding.
  window.addEventListener("error", function (event) {
    window.check("threw: " + event.message, false);
  });
  window.addEventListener("unhandledrejection", function (event) {
    window.check("rejected: " + String(event.reason), false);
  });

  /// @p detail is printed on a failure only: what the check saw.
  window.check = function (name, condition, detail) {
    var line = document.createElement("div");
    line.className = condition ? "pass" : "fail";
    line.textContent = name;
    if (!condition && detail !== undefined) {
      line.textContent += " - " + JSON.stringify(detail);
    }
    report.appendChild(line);
    total += 1;
    if (!condition) {
      failed += 1;
    }
    retally();
  };

  /// A heading: what the checks under it group into.
  window.note = function (text) {
    var line = document.createElement("div");
    line.className = "note";
    line.textContent = text;
    report.appendChild(line);
  };

  window.click = function (element) {
    element.dispatchEvent(new MouseEvent("click", { bubbles: true }));
    document.body.offsetHeight;
  };

  // `detail` counts the clicks, as a browser counts them.
  window.doubleClick = function (element) {
    element.dispatchEvent(
      new MouseEvent("click", { bubbles: true, detail: 1 }),
    );
    element.dispatchEvent(
      new MouseEvent("click", { bubbles: true, detail: 2 }),
    );
    element.dispatchEvent(
      new MouseEvent("dblclick", { bubbles: true, detail: 2 }),
    );
    document.body.offsetHeight;
  };

  /// A key as the browser sends it: to what holds the focus. @p more are
  /// fields of the event. Returns whether the page kept it from the browser.
  window.press = function (key, more, target) {
    return !(target || document.activeElement || document.body).dispatchEvent(
      new KeyboardEvent(
        "keydown",
        Object.assign({ key: key, bubbles: true, cancelable: true }, more),
      ),
    );
  };

  /// @p event with @p data as what it carries: WebKit leaves `dataTransfer` out
  /// of an input event a script creates.
  window.carrying = function (event, data) {
    Object.defineProperty(event, "dataTransfer", { value: data });
    return event;
  };

  /// @p event with @p ranges as what it changes, which WebKit before 27 leaves
  /// out as well.
  window.stating = function (event, ranges) {
    event.getTargetRanges = function () {
      return ranges;
    };
    return event;
  };

  /// Whether this browser leaves an applied `zoom` out of a rect, as WebKit
  /// before 27 does.
  window.unzoomedRects = function () {
    var outer = document.body.appendChild(document.createElement("div"));
    outer.style.zoom = "0.5";
    var inner = outer.appendChild(document.createElement("div"));
    inner.style.width = "100px";
    var width = inner.getBoundingClientRect().width;
    outer.remove();
    return width > 75;
  };

  // `run.cjs` reads it: a page that waits is not done.
  window.waiting = 0;
  function waited(promise) {
    window.waiting += 1;
    return promise.then(function (value) {
      window.waiting -= 1;
      return value;
    });
  }

  window.wait = function (ms) {
    return waited(
      new Promise(function (resolve) {
        setTimeout(resolve, ms || 0);
      }),
    );
  };

  /// After the frames an update and a redraw wait for.
  window.frames = function () {
    return new Promise(function (resolve) {
      requestAnimationFrame(function () {
        requestAnimationFrame(function () {
          setTimeout(resolve, 0);
        });
      });
    });
  };

  /// Resolves with `condition()` once it holds, or after a few seconds.
  window.until = function (condition) {
    return waited(
      new Promise(function (resolve) {
        var tries = 0;
        (function poll() {
          var value = condition();
          if (value || ++tries > 250) {
            resolve(value);
          } else {
            setTimeout(poll, 20);
          }
        })();
      }),
    );
  };

  window.same = function (a, b) {
    return JSON.stringify(a) === JSON.stringify(b);
  };

  /// Whether two lists of lengths are the same but for rounding.
  window.near = function (actual, expected) {
    return (
      actual.length === expected.length &&
      actual.every(function (value, i) {
        return Math.abs(value - expected[i]) < 0.6;
      })
    );
  };

  /// The operations in the log.
  window.ops = function () {
    return JSON.parse(odr.editing.getOperations()).ops;
  };

  /// The list of what the page tells the callback @p name, each as @p say
  /// puts it.
  window.recorded = function (name, say) {
    var list = [];
    odr[name] = function (detail) {
      list.push(say ? say(detail) : detail);
    };
    return list;
  };

  /// Another participant as the page knows it, or null.
  window.peer = function (client) {
    return (
      odr.editing.peers().filter(function (each) {
        return each.client === client;
      })[0] || null
    );
  };
})();
