// Loads the parts of the sheet editor, in the order `html/frontend.cpp` writes
// them.
[
  "sheet-values.js",
  "sheet-ranges.js",
  "sheet-styles.js",
  "sheet-editor.js",
  "sheet-editing.js",
].forEach(function (name) {
  document.write('<script src="' + name + '"></' + "script>");
});
