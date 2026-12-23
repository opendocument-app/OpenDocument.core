// The steps that put in a table and change its rows and columns.
(function () {
  "use strict";

  var odr = window.odr;
  var shared = odr.documentEditor;
  if (shared === undefined) {
    return;
  }

  // of `document-model.js`
  var mint = shared.mint;
  var idOf = shared.idOf;

  // of `document-steps.js`
  var byId = shared.byId;

  /// A table of @p rows by @p columns before @p paragraph, drawn as the
  /// renderer draws the one core writes: as wide as the text, in columns of
  /// one width, plain borders, an empty paragraph in each cell.
  function insertTableBefore(paragraph, rows, columns, given, paragraphs) {
    var id = given === undefined ? mint() : given;
    var ids = [];
    var table = document.createElement("table");
    table.setAttribute("cellpadding", "0");
    table.setAttribute("border", "0");
    table.setAttribute("cellspacing", "0");
    table.setAttribute("data-odr-id", String(id));
    table.style.width = "100%";
    if (document.body.getAttribute("data-odr-table-layout") === "fixed") {
      table.style.tableLayout = "fixed";
      table.style.overflowWrap = "break-word";
    }
    for (var column = 0; column < columns; ++column) {
      table.appendChild(document.createElement("col")).style.width =
        100 / columns + "%";
    }
    for (var row = 0; row < rows; ++row) {
      var line = table.appendChild(document.createElement("tr"));
      for (column = 0; column < columns; ++column) {
        var cell = line.appendChild(document.createElement("td"));
        cell.setAttribute(
          "style",
          "padding:0.097cm;border:0.5pt solid #000000;"
        );
        var inner = cell.appendChild(document.createElement("x-p"));
        var made = paragraphs === undefined ? mint() : paragraphs[ids.length];
        inner.setAttribute("style", "display:block;");
        inner.setAttribute("data-odr-id", String(made));
        inner.appendChild(document.createElement("br"));
        ids.push(made);
      }
    }
    return {
      element: table,
      ops: [
        {
          op: "insertTable",
          before: idOf(paragraph),
          rows: rows,
          columns: columns,
          id: id,
          paragraphs: ids,
        },
      ],
      apply: function () {
        paragraph.parentNode.insertBefore(table, paragraph);
      },
      revert: function () {
        table.parentNode.removeChild(table);
      },
    };
  }

  /// The grid of @p table: for each row and column the cell there, with the
  /// row and column it starts at. Null for a table whose rows leave a hole
  /// or fill grids of different widths.
  function tableGrid(table) {
    var rows = table.rows;
    var grid = [];
    for (var r = 0; r < rows.length; ++r) {
      grid.push([]);
    }
    for (r = 0; r < rows.length; ++r) {
      var column = 0;
      for (var i = 0; i < rows[r].cells.length; ++i) {
        var cell = rows[r].cells[i];
        while (grid[r][column] !== undefined) {
          ++column;
        }
        var bottom = Math.min(rows.length, r + cell.rowSpan);
        for (var below = r; below < bottom; ++below) {
          for (var right = column; right < column + cell.colSpan; ++right) {
            grid[below][right] = { cell: cell, row: r, column: column };
          }
        }
        column += cell.colSpan;
      }
    }
    var width = rows.length > 0 ? grid[0].length : 0;
    for (r = 0; r < grid.length; ++r) {
      if (grid[r].length !== width || grid[r].indexOf(undefined) >= 0) {
        return null;
      }
    }
    return width > 0 ? grid : null;
  }

  /// An empty cell in the style of @p like spanning @p columns, its
  /// paragraph @p id.
  function emptyCell(like, columns, id) {
    var cell = document.createElement("td");
    if (like.hasAttribute("style")) {
      cell.setAttribute("style", like.getAttribute("style"));
    }
    if (columns > 1) {
      cell.colSpan = columns;
    }
    var paragraph = cell.appendChild(document.createElement("x-p"));
    var model = like.querySelector("x-p");
    ["class", "style"].forEach(function (name) {
      if (model !== null && model.hasAttribute(name)) {
        paragraph.setAttribute(name, model.getAttribute(name));
      }
    });
    if (!paragraph.hasAttribute("style")) {
      paragraph.setAttribute("style", "display:block;");
    }
    paragraph.setAttribute("data-odr-id", String(id));
    paragraph.appendChild(document.createElement("br"));
    return cell;
  }

  /// The paragraph names @p given lists, else new ones.
  function namer(given) {
    var ids = [];
    return {
      ids: ids,
      next: function () {
        var id = given === undefined ? mint() : given[ids.length];
        ids.push(id);
        return id;
      },
    };
  }

  /// Inserts @p count rows at @p row of @p table, as `Table::insert_rows`
  /// does; the new cells' paragraphs named @p given.
  function insertRowsAt(table, row, count, given) {
    var grid = tableGrid(table);
    var rows = table.rows;
    var like = Math.min(row, rows.length - 1);
    var names = namer(given);
    var lines = [];
    var grown = [];
    for (var k = 0; k < count; ++k) {
      var line = document.createElement("tr");
      if (rows[like].hasAttribute("style")) {
        line.setAttribute("style", rows[like].getAttribute("style"));
      }
      for (var column = 0; column < grid[like].length; ++column) {
        var owner = grid[like][column];
        if (owner.row < row && owner.row + owner.cell.rowSpan > row) {
          if (k === 0 && owner.column === column) {
            grown.push(owner.cell);
          }
        } else if (owner.row !== like || owner.column === column) {
          line.appendChild(
            emptyCell(
              owner.cell,
              owner.row === like ? owner.cell.colSpan : 1,
              names.next()
            )
          );
        }
      }
      lines.push(line);
    }
    var last = rows[rows.length - 1];
    var before = row < rows.length ? rows[row] : last.nextSibling;
    var parent = row < rows.length ? rows[row].parentNode : last.parentNode;
    return {
      ops: [
        {
          op: "insertRows",
          id: idOf(table),
          row: row,
          count: count,
          paragraphs: names.ids,
        },
      ],
      apply: function () {
        lines.forEach(function (line) {
          parent.insertBefore(line, before);
        });
        grown.forEach(function (cell) {
          cell.rowSpan += count;
        });
      },
      revert: function () {
        lines.forEach(function (line) {
          parent.removeChild(line);
        });
        grown.forEach(function (cell) {
          cell.rowSpan -= count;
        });
      },
    };
  }

  /// Inserts @p count columns at @p column of @p table, as
  /// `Table::insert_columns` does.
  function insertColumnsAt(table, column, count, given) {
    var grid = tableGrid(table);
    var width = grid[0].length;
    var like = Math.min(column, width - 1);
    var names = namer(given);
    var placed = [];
    var grown = [];
    for (var r = 0; r < grid.length; ++r) {
      var owner = grid[r][like];
      if (
        owner.column < column &&
        owner.column + owner.cell.colSpan > column
      ) {
        if (owner.row === r) {
          grown.push(owner.cell);
        }
        continue;
      }
      var before = null;
      for (var c = column; c < width && before === null; ++c) {
        if (grid[r][c].row === r && grid[r][c].column === c) {
          before = grid[r][c].cell;
        }
      }
      for (var k = 0; k < count; ++k) {
        placed.push({
          cell: emptyCell(owner.cell, 1, names.next()),
          row: table.rows[r],
          before: before,
        });
      }
    }
    var columns = table.querySelectorAll(
      ":scope > col, :scope > colgroup > col"
    );
    var definitions = [];
    for (k = 0; columns.length > 0 && k < count; ++k) {
      definitions.push(columns[like].cloneNode(false));
    }
    return {
      ops: [
        {
          op: "insertColumns",
          id: idOf(table),
          column: column,
          count: count,
          paragraphs: names.ids,
        },
      ],
      apply: function () {
        placed.forEach(function (place) {
          place.row.insertBefore(place.cell, place.before);
        });
        grown.forEach(function (cell) {
          cell.colSpan += count;
        });
        definitions.forEach(function (definition) {
          var at = columns[like];
          at.parentNode.insertBefore(
            definition,
            column < width ? columns[column] : at.nextSibling
          );
        });
      },
      revert: function () {
        placed.forEach(function (place) {
          place.row.removeChild(place.cell);
        });
        definitions.forEach(function (definition) {
          definition.parentNode.removeChild(definition);
        });
        grown.forEach(function (cell) {
          cell.colSpan -= count;
        });
      },
    };
  }

  /// Removes @p count rows or columns, by @p rows, from @p at on, as
  /// `Table::delete_rows` and `delete_columns` do; null where a cell starts
  /// among them and spans past them, or they are all there are.
  function deleteCellsAt(table, rows, at, count) {
    var grid = tableGrid(table);
    var size = rows ? grid.length : grid[0].length;
    if (count >= size) {
      return null;
    }
    var end = at + count;
    var gone = [];
    var shrunk = [];
    var seen = new Set();
    for (var r = 0; r < grid.length; ++r) {
      for (var c = 0; c < grid[r].length; ++c) {
        var owner = grid[r][c];
        if (owner.row !== r || owner.column !== c || seen.has(owner.cell)) {
          continue;
        }
        seen.add(owner.cell);
        var start = rows ? r : c;
        var span = rows ? owner.cell.rowSpan : owner.cell.colSpan;
        var stop = start + span;
        if (start >= at && start < end) {
          if (stop > end) {
            return null;
          }
          gone.push(owner.cell);
        } else if (start < at && stop > at) {
          shrunk.push({ cell: owner.cell, by: Math.min(stop, end) - at });
        }
      }
    }
    var removed = [];
    if (rows) {
      for (r = at; r < end; ++r) {
        removed.push(table.rows[r]);
      }
    } else {
      var columns = table.querySelectorAll(
        ":scope > col, :scope > colgroup > col"
      );
      for (c = at; c < end && c < columns.length; ++c) {
        removed.push(columns[c]);
      }
      removed = removed.concat(gone);
    }
    var places = removed.map(function (node) {
      return { node: node, parent: node.parentNode, next: node.nextSibling };
    });
    var name = rows ? "rowSpan" : "colSpan";
    var op = { op: rows ? "deleteRows" : "deleteColumns", id: idOf(table) };
    op[rows ? "row" : "column"] = at;
    op.count = count;
    return {
      ops: [op],
      apply: function () {
        places.forEach(function (place) {
          place.parent.removeChild(place.node);
        });
        shrunk.forEach(function (change) {
          change.cell[name] -= change.by;
        });
      },
      revert: function () {
        for (var i = places.length - 1; i >= 0; --i) {
          places[i].parent.insertBefore(places[i].node, places[i].next);
        }
        shrunk.forEach(function (change) {
          change.cell[name] += change.by;
        });
      },
    };
  }

  /// The step of another participant's row or column @p op; throws where
  /// this page cannot take it.
  function remoteTableStep(op) {
    var table = byId(op.id);
    var rows = op.op.endsWith("Rows");
    var at = rows ? op.row : op.column;
    var grid = table.tagName === "TABLE" ? tableGrid(table) : null;
    if (grid === null) {
      throw new Error("no table " + op.id);
    }
    var step = null;
    if (op.op === "insertRows") {
      step = insertRowsAt(table, at, op.count, op.paragraphs);
    } else if (op.op === "insertColumns") {
      step = insertColumnsAt(table, at, op.count, op.paragraphs);
    } else {
      step = deleteCellsAt(table, rows, at, op.count);
    }
    var made = step === null ? null : step.ops[0].paragraphs;
    if (step === null || (made !== undefined && made.length !==
        (op.paragraphs || []).length)) {
      throw new Error("a table edit this page cannot follow");
    }
    return step;
  }

  Object.assign(shared, {
    insertTableBefore: insertTableBefore,
    tableGrid: tableGrid,
    insertRowsAt: insertRowsAt,
    insertColumnsAt: insertColumnsAt,
    deleteCellsAt: deleteCellsAt,
    remoteTableStep: remoteTableStep,
  });
})();
