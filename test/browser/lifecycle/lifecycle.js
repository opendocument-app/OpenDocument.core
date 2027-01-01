// Creates and destroys documents, and checks that each leaves nothing.
(function () {
  "use strict";

  window.create = function (root, options) {
    return window.odrFrontend.registry.create(root, Object.assign({}, options));
  };

  /// A root with @p markup, in the page.
  window.rootOf = function (markup) {
    var root = document.createElement("div");
    root.innerHTML = markup;
    document.body.appendChild(root);
    return root;
  };

  /// Makes a root one the reader edits.
  window.editable = function (root) {
    root.setAttribute("data-odr-editable", "true");
    root.setAttribute("data-odr-keyboard", "navigation shortcuts");
    return root;
  };

  /// A text of one paragraph with one run.
  window.textMarkup = function (text) {
    return (
      '<div class="odr-text-flow"><x-p style="display:block;" data-odr-id="2"><x-s data-odr-id="3">' +
      text +
      "</x-s><wbr></x-p></div>"
    );
  };

  /// Types at the caret of `root`.
  window.type = function (root, data) {
    root.dispatchEvent(
      new InputEvent("beforeinput", {
        inputType: "insertText",
        data: data,
        bubbles: true,
        cancelable: true,
      }),
    );
  };

  window.pointer = function (page, type, x, y) {
    page.scrollIntoView();
    var rect = page.getBoundingClientRect();
    page.dispatchEvent(
      new PointerEvent(type, {
        clientX: rect.left + x,
        clientY: rect.top + y,
        bubbles: true,
        cancelable: true,
        pointerId: 1,
        button: 0,
      }),
    );
  };

  function outside(root) {
    var copy = document.documentElement.cloneNode(true);
    var path = [];
    for (var at = root; at !== document.documentElement; at = at.parentNode) {
      path.unshift(Array.prototype.indexOf.call(at.parentNode.childNodes, at));
    }
    var inner = path.reduce(function (node, index) {
      return node.childNodes[index];
    }, copy);
    inner.remove();
    var report = copy.querySelector("#report");
    if (report !== null) {
      report.remove();
    }
    return copy.outerHTML;
  }

  /// The markup of `root`; an attribute left empty is as good as none.
  function markupOf(root) {
    return root.outerHTML.replace(/ (class|style)=""/g, "");
  }

  /// Creates a document in `root`, lets `use(api)` work with it and destroys
  /// it, twice. `edited` says that `use` changes the document itself.
  window.lifecycle = async function (name, options) {
    var root = options.root;
    for (var round = 1; round <= 2; ++round) {
      var title = name + (round === 1 ? ": " : ", again: ");
      var markup = markupOf(root);
      var around = outside(root);
      var mark = leaks.mark();
      var context = create(root, options.api);
      var given = Object.keys(options.api || {});
      check(
        title + "offers its API",
        options.offers.every(function (key) {
          return context.api[key] !== undefined;
        }),
        Object.keys(context.api),
      );
      await options.use(context.api, root, context);
      context.destroy();
      context.destroy();
      check(
        title + "nothing runs on",
        leaks.since(mark).length === 0,
        leaks.since(mark),
      );
      if (!options.edited) {
        check(
          title + "the markup is as before",
          markupOf(root) === markup,
          markupOf(root),
        );
      }
      check(
        title + "the page around it is as before",
        outside(root) === around,
      );
      check(
        title + "the API is gone",
        Object.keys(context.api).every(function (key) {
          return (
            key === "destroy" ||
            given.indexOf(key) !== -1 ||
            /^on[A-Z]/.test(key)
          );
        }),
        Object.keys(context.api),
      );
    }
  };
})();
