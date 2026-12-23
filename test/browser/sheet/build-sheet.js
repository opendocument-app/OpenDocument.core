/// Writes the sheet a page checks, as `translate_sheet` does: @p cells holds
/// the rows, a cell being its text or `{text, attributes}`.
function buildSheet(index, cells) {
  "use strict";
  var escaped = function (text) {
    return String(text)
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/"/g, "&quot;");
  };
  var cols =
    '<col class="odr-sheet-gutter">' +
    cells[0]
      .map(function () {
        return '<col style="width:80px">';
      })
      .join("");
  var headers = cells[0]
    .map(function (cell, column) {
      return (
        '<th class="odr-sheet-column-header">' +
        String.fromCharCode(65 + column) +
        "</th>"
      );
    })
    .join("");
  var rows = cells
    .map(function (row, at) {
      var tds = row
        .map(function (cell) {
          var stated =
            typeof cell === "object" ? cell : { text: cell, attributes: {} };
          var attributes = Object.assign({}, stated.attributes);
          if (typeof stated.text === "number") {
            attributes.class = "odr-value-type-float";
          }
          return (
            '<td style="max-width:0;white-space:nowrap"' +
            Object.keys(attributes)
              .map(function (name) {
                return " " + name + '="' + escaped(attributes[name]) + '"';
              })
              .join("") +
            ">" +
            escaped(stated.text) +
            "</td>"
          );
        })
        .join("");
      return (
        '<tr><th class="odr-sheet-row-header">' +
        (at + 1) +
        "</th>" +
        tds +
        "</tr>"
      );
    })
    .join("");
  document.write(
    '<div class="odr-sheet" data-odr-sheet="' +
      index +
      '" data-odr-sheet-extent="' +
      cells[0].length +
      "," +
      cells.length +
      '" data-odr-sheet-max="16384,1048576" data-odr-sheet-default-size="80,20" style="--odr-sheet-gutter:30px;--odr-sheet-width:' +
      (30 + 80 * cells[0].length) +
      'px"><table class="odr-sheet-head">' +
      cols +
      '<thead><tr><th class="odr-sheet-corner" style="width:calc(1ch + 14px)"></th>' +
      headers +
      '</tr></thead></table><table class="odr-sheet-rows odr-chunk odr-chunk-near">' +
      cols +
      "<tbody>" +
      rows +
      "</tbody></table></div>",
  );
}

function sheetEditor() {
  "use strict";
  return document.querySelector(".odr-sheet-editor");
}
function pressKey(key, more) {
  "use strict";
  var event = new KeyboardEvent(
    "keydown",
    Object.assign({ key: key, bubbles: true, cancelable: true }, more),
  );
  (sheetEditor() || document.body).dispatchEvent(event);
}
function sheetOps() {
  "use strict";
  return JSON.parse(odr.editing.getOperations()).ops;
}
/// The rows as they show, each the label and the cells.
function shownRows() {
  "use strict";
  return Array.from(
    document.querySelectorAll(".odr-sheet-rows tr"),
    function (tr) {
      return Array.from(tr.cells, function (cell) {
        return cell.textContent;
      }).join(" ");
    },
  ).join("|");
}
