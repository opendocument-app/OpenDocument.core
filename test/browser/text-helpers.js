// What the pages with a text share: where the caret is put, what is typed
// there, and how others in the text show. `checks.js` goes ahead of it.
(function () {
  "use strict";

  window.byId = function (id) {
    return document.querySelector('[data-odr-id="' + id + '"]');
  };

  /// A run, by its id.
  function run(id) {
    return document.querySelector('x-s[data-odr-id="' + id + '"]');
  }
  window.run = run;

  /// The paragraphs of the text.
  window.texts = function () {
    return Array.from(
      document.querySelectorAll("#flow x-p[data-odr-id]"),
      function (p) {
        return p.textContent;
      },
    ).join("|");
  };

  /// Selects, or puts the caret at a place that has no end.
  function select(node, offset, endNode, endOffset) {
    window
      .getSelection()
      .setBaseAndExtent(
        node,
        offset,
        endNode === undefined ? node : endNode,
        endOffset === undefined ? offset : endOffset,
      );
  }
  window.select = select;

  /// The same with places in the text of runs, by their ids.
  function selectRuns(id, offset, endId, endOffset) {
    select(
      run(id).firstChild,
      offset,
      run(endId === undefined ? id : endId).firstChild,
      endOffset,
    );
  }
  window.selectRuns = selectRuns;

  /// Whether the last `input` was kept from the browser.
  window.prevented = null;

  /// Sends a `beforeinput`, with @p more fields of the event. `"taken"` where
  /// the editor did the edit itself, `"refused"` where it said no: both cancel
  /// the event, so what tells them apart is the page's list of `refusals`.
  function input(type, data, more) {
    var refused = window.refusals || [];
    var before = refused.length;
    var event = new InputEvent(
      "beforeinput",
      Object.assign(
        {
          inputType: type,
          data: data === undefined ? null : data,
          bubbles: true,
          cancelable: true,
        },
        more,
      ),
    );
    if (more && more.dataTransfer) {
      carrying(event, more.dataTransfer);
    }
    if (more && more.targetRanges) {
      stating(event, more.targetRanges);
    }
    (document.querySelector(".odr-text-body") || document.body).dispatchEvent(
      event,
    );
    window.prevented = event.defaultPrevented;
    return refused.length > before ? "refused" : "taken";
  }
  window.input = input;

  /// Types into a run.
  window.type = function (id, offset, text) {
    selectRuns(id, offset);
    input("insertText", text);
  };

  function caretOf(client) {
    return document.querySelector('[data-odr-highlight="peer-' + client + '"]');
  }
  window.caretOf = caretOf;

  /// Whether the caret of @p client shows at @p offset into a text node.
  window.caretStandsAt = function (client, node, offset) {
    var range = document.createRange();
    range.setStart(node, offset);
    var rects = range.getClientRects();
    var rect = rects[rects.length - 1];
    var shown = caretOf(client);
    var moved =
      shown &&
      /translate\(([-0-9.]+)px, *([-0-9.]+)px\)/.exec(shown.style.transform);
    return (
      !!moved &&
      shown.style.display !== "none" &&
      Math.abs(Number(moved[1]) - rect.left) < 1 &&
      Math.abs(Number(moved[2]) - rect.top) < 1
    );
  };

  /// The text in the colour of @p client, or null where the browser has no
  /// highlights.
  window.tinted = function (client) {
    if (typeof CSS === "undefined" || CSS.highlights === undefined) {
      return null;
    }
    return Array.from(
      CSS.highlights.get("odr-peer-" + client) || [],
      String,
    ).join(",");
  };
})();
