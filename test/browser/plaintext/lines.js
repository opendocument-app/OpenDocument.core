// The lines of the page, as its checks read them and put the caret there.
(function () {
  "use strict";

  function lineNodes() {
    return document.querySelectorAll(".odr-text-lines > div");
  }
  window.lineNodes = lineNodes;

  window.lines = function () {
    return Array.from(lineNodes(), function (line) {
      return line.textContent;
    }).join("|");
  };

  /// The number each chunk counts from.
  window.starts = function () {
    return Array.from(
      document.querySelector(".odr-text-body").children,
      function (chunk) {
        return chunk.firstElementChild.style.counterReset.replace(
          "odr-line ",
          "",
        );
      },
    ).join("|");
  };

  window.caretAt = function (index, offset) {
    select(lineNodes()[index].firstChild, offset);
  };
})();
