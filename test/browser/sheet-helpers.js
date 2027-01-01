// What the pages with a sheet share: the markup of one, its cells, and how a
// reader types into it. It goes ahead of the sheet.
(function () {
  "use strict";

  var OWN = ["class", "style", "colspan", "rowspan"];

  /// The attributes of `names` as markup; a name HTML has none of is one of
  /// ours and stands for `data-odr-<name>`.
  function attributes(names) {
    return Object.keys(names)
      .filter(function (name) {
        return names[name];
      })
      .map(function (name) {
        var value = String(names[name])
          .replace(/&/g, "&amp;")
          .replace(/"/g, "&quot;");
        var whole = OWN.indexOf(name) === -1 ? "data-odr-" + name : name;
        return " " + whole + '="' + value + '"';
      })
      .join("");
  }

  function cellMarkup(cell, plain) {
    var stated = typeof cell === "object" ? cell : { text: cell };
    var given = Object.assign({}, stated);
    ["text", "html", "kind"].forEach(function (name) {
      delete given[name];
    });
    var kind = stated.kind || (typeof stated.text === "number" && "float");
    given.class = [kind && "odr-value-type-" + kind, given.lock && "odr-locked"]
      .filter(Boolean)
      .join(" ");
    if (given.style === undefined && !plain) {
      given.style = "max-width:0;white-space:nowrap";
    }
    var text = String(stated.text === undefined ? "" : stated.text);
    return (
      "<td" +
      attributes(given) +
      ">" +
      (stated.html || text.replace(/&/g, "&amp;").replace(/</g, "&lt;")) +
      "</td>"
    );
  }

  /// The markup of sheet `index`, as `translate_sheet` writes it.
  ///
  /// A cell of `rows` is its text, or `{text, ...}` with the attributes of its
  /// `td` (`{text: 6, formula: "SUM(A1:A3)"}`), or `{html, ...}`. A number is a
  /// float cell, and `kind` names another type.
  ///
  /// The options are attributes of the sheet (`name`, `cut`), and: `width` of a
  /// column in px, `grid` with the most columns and rows ("6,8"), and `plain`
  /// for cells that state no style.
  window.sheetMarkup = function (index, rows, options) {
    var given = Object.assign({ sheet: String(index) }, options);
    var width = given.width || 80;
    var columns = rows[0].reduce(function (count, cell) {
      return count + Number(cell.colspan || 1);
    }, 0);
    given.class = ("odr-sheet " + (given.class || "")).trim();
    if (given.grid) {
      given["sheet-extent"] = columns + "," + rows.length;
      given["sheet-max"] = given.grid;
      given["sheet-default-size"] = "50,20";
      given.style =
        "--odr-sheet-gutter: 30px; --odr-sheet-width: " +
        (30 + width * columns) +
        "px;";
    }
    given["sheet-name"] = given.name;
    ["width", "grid", "name", "plain"].forEach(function (name) {
      delete given[name];
    });
    var cols = '<col class="odr-sheet-gutter">';
    var headers = "";
    for (var column = 0; column < columns; ++column) {
      cols += '<col style="width: ' + width + 'px">';
      headers +=
        '<th class="odr-sheet-column-header">' +
        String.fromCharCode(65 + column) +
        "</th>";
    }
    return (
      "<div" +
      attributes(given) +
      '><table class="odr-sheet-head">' +
      cols +
      '<thead><tr><th class="odr-sheet-corner"></th>' +
      headers +
      '</tr></thead></table><table class="odr-sheet-rows odr-chunk odr-chunk-near">' +
      cols +
      "<tbody>" +
      rows
        .map(function (row, at) {
          return (
            '<tr><th class="odr-sheet-row-header">' +
            (at + 1) +
            "</th>" +
            row
              .map(function (cell) {
                return cellMarkup(cell, options && options.plain);
              })
              .join("") +
            "</tr>"
          );
        })
        .join("") +
      "</tbody></table></div>"
    );
  };

  /// Writes that sheet where the script stands.
  window.buildSheet = function (index, rows, options) {
    document.write(sheetMarkup(index, rows, options));
  };

  function cell(column, row) {
    return odr.sheet.cellAt(column, row);
  }
  window.cell = cell;

  function text(column, row) {
    return cell(column, row).textContent;
  }
  window.text = text;

  /// The open editor, or null.
  function editor() {
    return document.querySelector(".odr-sheet-editor");
  }
  window.editor = editor;

  /// Types into a cell and commits it.
  window.write = function (column, row, typed) {
    odrFrontend.home.parts.editing.editAt(column, row);
    editor().value = typed;
    press("Enter", {}, editor());
  };

  /// Where the pin stands, as `column,row`, or null.
  window.pinned = function () {
    var at = odr.sheet.pinned();
    return at === null ? null : at.column + "," + at.row;
  };

  /// The texts of a column, from the first row to the last.
  window.column = function (index) {
    var texts = [];
    for (var row = 0; cell(index, row) !== null; ++row) {
      texts.push(text(index, row));
    }
    return texts.join(",");
  };

  /// The rows as they show, each the label and the cells.
  window.shownRows = function () {
    return Array.from(
      document.querySelectorAll(".odr-sheet-rows tr"),
      function (tr) {
        return Array.from(tr.cells, function (cell) {
          return cell.textContent;
        }).join(" ");
      },
    ).join("|");
  };

  /// The cells marked stale.
  window.staleNow = function () {
    return Array.from(
      document.querySelectorAll(".odr-sheet-stale"),
      function (td) {
        var at = odr.sheet.positionOf(td);
        return at.column + "," + at.row;
      },
    ).join(" ");
  };
})();
