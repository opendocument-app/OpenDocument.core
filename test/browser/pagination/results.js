// The report of the pages that take long: `run.cjs` waits for `finish`, not
// for a count that stands still.
(function () {
  "use strict";

  var results = document.getElementById("results");
  var lines = [];
  var failures = 0;

  function say(line) {
    lines.push(line);
    results.textContent = lines.join("\n");
  }

  /// @p value is printed on a failure only: what the check saw.
  window.check = function (ok, message, value) {
    if (!ok) ++failures;
    say(
      (ok ? "PASS " : "FAIL ") +
        message +
        (ok || value === undefined ? "" : ": " + JSON.stringify(value)),
    );
  };

  window.delay = function (ms) {
    return new Promise(function (resolve) {
      setTimeout(resolve, ms);
    });
  };

  /// Whether @p condition comes to hold within some seconds.
  window.until = async function (condition) {
    for (var i = 0; i < 400; ++i) {
      if (condition()) return true;
      await delay(20);
    }
    return false;
  };

  window.finish = function () {
    say(failures ? failures + " failed" : "all passed");
    document.body.setAttribute("data-test-result", failures ? "fail" : "pass");
  };
})();
