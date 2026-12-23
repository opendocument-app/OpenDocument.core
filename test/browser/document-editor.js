// Loads the parts of the text editor, in the order `html/frontend.cpp` writes
// them. Added to a parsed page it sends `editor-loaded` when they have run.
(function () {
  var parts = [
    "document-model.js",
    "document-caret.js",
    "document-lists.js",
    "document-steps.js",
    "document-tables.js",
    "document-session.js",
    "document-format.js",
    "document-input.js",
    "document.js",
  ];
  if (document.readyState === "loading") {
    parts.forEach(function (name) {
      document.write('<script src="' + name + '"></' + "script>");
    });
    return;
  }
  parts.forEach(function (name, index) {
    var script = document.createElement("script");
    script.src = name;
    script.async = false;
    if (index === parts.length - 1) {
      script.onload = function () {
        window.dispatchEvent(new Event("editor-loaded"));
      };
    }
    document.body.appendChild(script);
  });
})();
