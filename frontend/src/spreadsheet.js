// Every sheet of the page gets the script below to itself, and `odr.sheet`
// answers for the one the reader is in (`spreadsheet-editing.md`).
(function (bindSheet) {
  "use strict";

  var tables = document.querySelectorAll(".odr-sheet");
  if (tables.length === 0) {
    return;
  }
  var odr = (window.odr = window.odr || {});

  var apis = [];
  // the sheet pinned last, else the one shown
  var active = null;

  // One pin on the page: a sheet that takes one clears the others', or a
  // key would reach two of them.
  function activate(api) {
    active = api;
    apis.forEach(function (other) {
      if (other !== api && other.pinned() !== null) {
        other.pin(null);
      }
    });
  }

  var bound = new WeakMap();

  /// Takes the sheets the page holds now, in its order, and binds a new one.
  function followSheets() {
    var at = apis.indexOf(active);
    var held = Array.prototype.map.call(
      document.querySelectorAll(".odr-sheet"),
      function (table) {
        if (!bound.has(table)) {
          bound.set(table, bindSheet(table, activate));
        }
        return bound.get(table);
      },
    );
    apis.splice.apply(apis, [0, apis.length].concat(held));
    if (apis.indexOf(active) === -1) {
      active = apis[Math.min(Math.max(at, 0), apis.length - 1)];
    }
  }
  followSheets();

  // Under a single-page layout the reader is in the sheet shown.
  function followPage() {
    apis.forEach(function (api) {
      if (api.table.classList.contains("odr-page-current")) {
        active = api;
        api.refresh();
      }
    });
  }
  followPage();
  document.addEventListener("odr-page-change", followPage);

  Object.defineProperty(odr, "sheet", {
    configurable: true,
    get: function () {
      return active;
    },
  });
  odr.sheets = apis;
  odr.followSheets = followSheets;
  /// Makes the sheet @p table is the one `odr.sheet` answers for.
  odr.activateSheet = function (table) {
    activate(odr.sheetFor(table));
  };
  // The sheet a table is, which the editor beside this script works on.
  odr.sheetFor = function (table) {
    for (var i = 0; i < apis.length; ++i) {
      if (apis[i].table === table) {
        return apis[i];
      }
    }
    return null;
  };
  odr.goToCell = function (column, row) {
    return active.goToCell(column, row);
  };
})(function (table, activate) {
  "use strict";

  // The sheet: the ruler, and a table for each chunk of rows
  // (`lazy-loading.md` decision 3).
  var odr = (window.odr = window.odr || {});

  var merged = table.querySelector("td[colspan],td[rowspan]") !== null;

  // the position map is built off the rows the page has, and a chunk that
  // loads later may bring a merge
  table.addEventListener("odr-chunk-filled", function (event) {
    index = null;
    merged =
      merged || event.target.querySelector("td[colspan],td[rowspan]") !== null;
  });
  var head = table.querySelector(".odr-sheet-head");
  var headerRow = head.tHead.rows[0];
  var chunks = table.getElementsByClassName("odr-sheet-rows");

  // Every row of every chunk, in the order the page shows them.
  function bodyRows() {
    return table.querySelectorAll(".odr-sheet-rows>tbody>tr");
  }

  // The `tbody` a row goes into past the last one, a new chunk where every
  // chunk went with the rows it held.
  function lastBody() {
    if (chunks.length > 0) {
      return chunks[chunks.length - 1].tBodies[0];
    }
    var chunk = document.createElement("table");
    chunk.className = "odr-sheet-rows odr-chunk odr-chunk-near";
    chunk.appendChild(cloneColumns());
    chunk.appendChild(document.createElement("tbody"));
    table.insertBefore(chunk, layers === null ? null : layers.below);
    if (odr.chunks !== undefined) {
      odr.chunks.observe(chunk);
    }
    return chunk.tBodies[0];
  }

  // The `col`s of the ruler, for a table that has none.
  function cloneColumns() {
    var fragment = document.createDocumentFragment();
    head.querySelectorAll("col").forEach(function (col) {
      fragment.appendChild(col.cloneNode(false));
    });
    return fragment;
  }

  // Every table states the sheet's width, so a column that goes in or out
  // changes it by @p pixels.
  function widen(pixels) {
    var width = parseFloat(table.style.getPropertyValue("--odr-sheet-width"));
    if (!isNaN(width)) {
      table.style.setProperty("--odr-sheet-width", width + pixels + "px");
    }
  }

  // Takes a chunk with no row left away, because it would keep its height.
  // One that has not loaded its rows yet keeps them to come.
  function dropEmptyChunks() {
    for (var i = chunks.length - 1; i >= 0; --i) {
      if (
        chunks[i].tBodies[0].rows.length === 0 &&
        !chunks[i].hasAttribute("data-odr-chunk-src")
      ) {
        chunks[i].remove();
      }
    }
  }

  var style = document.createElement("style");
  document.head.appendChild(style);

  var hovered = -1;
  var pinnedColumn = -1;
  var pinnedRow = null;
  var pinnedCell = null;

  // The empty grid past the content (`spreadsheet-editing.md`), read off what
  // the renderer states.
  function pairOf(name) {
    var value = table.getAttribute(name);
    if (value === null) {
      return null;
    }
    var parts = value.split(",").map(Number);
    return parts.length === 2 && parts.every(isFinite) ? parts : null;
  }

  var extent = pairOf("data-odr-sheet-extent");
  var maximum = pairOf("data-odr-sheet-max");
  var defaultSize = pairOf("data-odr-sheet-default-size");
  var cutAt = pairOf("data-odr-cut");
  // past a cut edge the sheet holds what the page does not show
  var growsRight = extent !== null && (cutAt === null || cutAt[0] <= extent[0]);
  var growsDown = extent !== null && (cutAt === null || cutAt[1] <= extent[1]);
  var contentRows = extent === null ? 0 : extent[1];
  // a browser lays out no element much taller than this
  var heightLimit = 15000000;
  var gridOn = false;
  var extraColumns = 0;
  var extraRows = 0;
  // an empty cell pinned, where no `td` is
  var emptyPin = null;
  var layers = null;

  // this sheet's own, where a page holds several
  var scoped = table.hasAttribute("data-odr-sheet")
    ? '.odr-sheet[data-odr-sheet="' +
      table.getAttribute("data-odr-sheet") +
      '"]'
    : ".odr-sheet";

  // Column 0 is the gutter, which labels no column.
  function columnRule(index, wash, scope) {
    if (index < 1) {
      return "";
    }
    return (
      scoped +
      " " +
      scope +
      "tr>:nth-child(" +
      (index + 1) +
      "){background-image:linear-gradient(" +
      wash +
      "," +
      wash +
      ")}"
    );
  }

  // The ruler reacts harder than the cells: it is the label being followed.
  function paint() {
    style.textContent =
      columnRule(hovered, "var(--odr-sheet-wash)", "") +
      columnRule(pinnedColumn, "var(--odr-sheet-wash-pinned)", "") +
      columnRule(hovered, "var(--odr-sheet-wash-ruler)", "thead ") +
      columnRule(pinnedColumn, "var(--odr-sheet-wash-ruler)", "thead ");
  }

  // What the wash paints: the cell's place among the ones written beside it,
  // gutter included, which is what `nth-child` counts. Not a position - a
  // merge writes nothing for a covered one, and gets no wash either.
  function rulerColumn(cell) {
    return cell !== null && !merged ? cell.cellIndex : -1;
  }

  // The gutter's label, which names the row wherever a sort has put it.
  function rowOf(tr) {
    return Number(tr.cells[0].textContent) - 1;
  }

  var index = null;

  // Whether a cell above still reaches into @p row.
  function holds(above, row) {
    return above !== undefined && above.last >= row;
  }

  // A row by its label and, where the sheet merges, its cells by position.
  // Walked once: a merged sheet is offered no sort control, so the rows are
  // still in the file's order here and one pass can carry the rowspans down.
  function build() {
    var index = { rows: new Map(), positions: new Map() };
    var covered = [];
    var rows = bodyRows();
    for (var i = 0; i < rows.length; ++i) {
      var tr = rows[i];
      var row = rowOf(tr);
      var line = [];
      index.rows.set(row, { tr: tr, cells: line });
      if (!merged) {
        continue;
      }
      var column = 0;
      for (var j = 1; j < tr.cells.length; ++j) {
        var td = tr.cells[j];
        while (holds(covered[column], row)) {
          line[column] = covered[column].cell;
          ++column;
        }
        var columns = Number(td.getAttribute("colspan") || 1);
        var last = row + Number(td.getAttribute("rowspan") || 1) - 1;
        for (var k = 0; k < columns; ++k) {
          line[column + k] = td;
          covered[column + k] = { last: last, cell: td };
        }
        index.positions.set(td, { column: column, row: row });
        column += columns;
      }
      // A rowspan reaching past the row's last cell covers the rest of it.
      for (; column < covered.length; ++column) {
        if (holds(covered[column], row)) {
          line[column] = covered[column].cell;
        }
      }
    }
    return index;
  }

  function indexed() {
    if (index === null) {
      index = build();
    }
    return index;
  }

  // The `td` at a position, or null past the sheet's extent. A position a
  // merge covers answers with the cell covering it, which is the one the file
  // states and an op names.
  function cellAt(column, row) {
    var entry = indexed().rows.get(row);
    if (entry === undefined || column < 0) {
      return null;
    }
    var cell = merged ? entry.cells[column] : entry.tr.cells[column + 1];
    return cell === undefined ? null : cell;
  }

  // The labels as a sort shows them, null while they stand in the file's order.
  function sortedLabels() {
    var index = indexed();
    if (index.sorted === undefined) {
      var labels = Array.from(index.rows.keys());
      var inOrder = labels.every(function (label, place) {
        return place === 0 || labels[place - 1] < label;
      });
      index.sorted = inOrder ? null : labels;
    }
    return index.sorted;
  }

  // Where row @p row shows among the rows, and the row shown at @p place. A
  // row past the content stands where its number says.
  function placeOf(row) {
    var labels = sortedLabels();
    var place = labels === null ? -1 : labels.indexOf(row);
    return place === -1 ? row : place;
  }
  function rowAt(place) {
    var labels = sortedLabels();
    return labels === null || labels[place] === undefined
      ? place
      : labels[place];
  }

  // The row @p by further down than @p row as the sheet shows them.
  function rowBeside(row, by) {
    return rowAt(placeOf(row) + by);
  }

  // Where a `td` sits, the way an op names it. Null for anything else - a
  // header, a cell of another table, one an edit took away.
  function positionOf(cell) {
    if (cell === null || cell.tagName !== "TD" || !table.contains(cell)) {
      return null;
    }
    if (merged) {
      var position = indexed().positions.get(cell);
      return position === undefined
        ? null
        : { column: position.column, row: position.row };
    }
    return { column: cell.cellIndex - 1, row: rowOf(cell.parentElement) };
  }

  var raisedCell = null;
  var raisedWrapper = null;
  var raisedContent = null;

  // The block the cell writes, or the cell where it writes none. `null` for
  // anything else — a shape, several blocks — which is not raised.
  function boxOf(cell) {
    if (cell.childElementCount === 0) {
      return cell;
    }
    var only = cell.firstElementChild;
    return cell.childElementCount === 1 && only.tagName === "X-P" ? only : null;
  }

  // Past the cell's edge by the spill `translate_sheet` measured, at the edge
  // where it clips, unbounded where it does neither.
  function visibleRight(cell) {
    var style = getComputedStyle(cell);
    var right = cell.getBoundingClientRect().right;
    var inset = /inset\(([^)]*)\)/.exec(style.clipPath || "");
    if (inset !== null) {
      var sides = inset[1].trim().split(/\s+/);
      return sides.length > 1 ? right - parseFloat(sides[1]) : right;
    }
    return style.overflow === "visible" ? Infinity : right;
  }

  // On the text, not the box: what is cut off is the string running past where
  // the cell still paints.
  function cutOff(cell, box) {
    var range = document.createRange();
    range.selectNodeContents(box);
    var ink = range.getBoundingClientRect();
    var rect = cell.getBoundingClientRect();
    return (
      ink.width > 0 &&
      (ink.right > visibleRight(cell) + 1 ||
        (getComputedStyle(cell).overflow !== "visible" &&
          ink.bottom > rect.bottom + 1))
    );
  }

  function lower() {
    if (raisedCell === null) {
      return;
    }
    raisedCell.classList.remove("odr-sheet-raised");
    if (raisedWrapper !== null) {
      while (raisedWrapper.firstChild) {
        raisedCell.insertBefore(raisedWrapper.firstChild, raisedWrapper);
      }
      raisedWrapper.remove();
      raisedWrapper = null;
    }
    raisedContent = null;
    raisedCell = null;
  }

  // Over its neighbours rather than pushing them aside.
  function raise(cell) {
    lower();
    if (cell === null || cell.tagName !== "TD") {
      return;
    }
    var box = boxOf(cell);
    if (box === null || !cutOff(cell, box)) {
      return;
    }
    if (box === cell) {
      raisedWrapper = document.createElement("span");
      raisedWrapper.className = "odr-sheet-raised-box";
      while (cell.firstChild) {
        raisedWrapper.appendChild(cell.firstChild);
      }
      cell.appendChild(raisedWrapper);
      box = raisedWrapper;
    }
    cell.classList.add("odr-sheet-raised");
    raisedCell = cell;
    raisedContent = box;
  }

  function pin(column, row, cell) {
    lower();
    focus = null;
    pinEmpty(null);
    if (pinnedRow !== null) {
      pinnedRow.classList.remove("odr-sheet-pinned");
    }
    if (pinnedCell !== null) {
      pinnedCell.classList.remove("odr-sheet-pinned-cell");
    }

    pinnedColumn = column;
    pinnedRow = row;
    pinnedCell = cell;
    if (cell !== null) {
      activate(api);
    }

    if (pinnedRow !== null) {
      pinnedRow.classList.add("odr-sheet-pinned");
    }
    if (pinnedCell !== null) {
      pinnedCell.classList.add("odr-sheet-pinned-cell");
      raise(pinnedCell);
    }
    paint();
    paintSelection();
  }

  // The corner a gesture moved, the pin being the other; null while the
  // selection is the pin alone.
  var focus = null;
  var selected = [];

  function lastRow() {
    var last = -1;
    indexed().rows.forEach(function (entry, row) {
      last = Math.max(last, row);
    });
    return last;
  }

  function lastColumn() {
    return headerRow.children.length - 2;
  }

  // The rectangle the pin and the focus span, a header's row or column across
  // the rendered extent, null where nothing is pinned. `rows` are the first
  // and the last one shown, which `selectedRows` lists.
  function selectionOf() {
    var at = pinnedPosition();
    if (at === null) {
      return null;
    }
    if (at.column === null && at.row === null) {
      return null;
    }
    if (at.row === null) {
      return {
        columns: [at.column, at.column],
        rows: [rowAt(0), rowAt(lastRow())],
        focus: null,
      };
    }
    if (at.column === null) {
      return {
        columns: [0, lastColumn()],
        rows: [at.row, at.row],
        focus: null,
      };
    }
    var to = focus === null ? at : focus;
    var above = placeOf(at.row) <= placeOf(to.row);
    return {
      columns: [Math.min(at.column, to.column), Math.max(at.column, to.column)],
      rows: above ? [at.row, to.row] : [to.row, at.row],
      focus: { column: to.column, row: to.row },
    };
  }

  // The rows of the selection, in the order the sheet shows them.
  function selectedRows() {
    var range = selectionOf();
    var result = [];
    if (range !== null) {
      var last = placeOf(range.rows[1]);
      for (var place = placeOf(range.rows[0]); place <= last; ++place) {
        result.push(rowAt(place));
      }
    }
    return result;
  }

  // Every cell of the selection once, at the position an op names it by: a
  // merge answers with its anchor.
  function selectedCells() {
    var range = selectionOf();
    var result = [];
    if (range === null) {
      return result;
    }
    var seen = new Set();
    selectedRows().forEach(function (row) {
      for (
        var column = range.columns[0];
        column <= range.columns[1];
        ++column
      ) {
        var cell = cellAt(column, row);
        if (cell === null || seen.has(cell)) {
          continue;
        }
        seen.add(cell);
        var position = positionOf(cell);
        result.push({ cell: cell, column: position.column, row: position.row });
      }
    });
    return result;
  }

  // The pin's outline marks a single cell, so only a wider selection is washed.
  function paintSelection() {
    for (var i = 0; i < selected.length; ++i) {
      selected[i].classList.remove("odr-sheet-selected");
    }
    selected = [];
    var cells = selectedCells();
    if (cells.length > 1) {
      for (var j = 0; j < cells.length; ++j) {
        cells[j].cell.classList.add("odr-sheet-selected");
        selected.push(cells[j].cell);
      }
    }
    table.dispatchEvent(new CustomEvent("odr-sheet-select"));
  }

  // Moves the focus to @p position, the pin staying where it is. False where
  // no cell is pinned or the sheet holds none there.
  function select(position) {
    var at = pinnedPosition();
    if (at === null || at.column === null || at.row === null) {
      return false;
    }
    if (cellAt(position.column, position.row) === null) {
      return false;
    }
    if (
      focus !== null &&
      focus.column === position.column &&
      focus.row === position.row
    ) {
      return true;
    }
    focus = { column: position.column, row: position.row };
    paintSelection();
    return true;
  }

  // What is pinned: a cell, or a whole column or row where a header is, the
  // axis that header does not name being null. Null where nothing is pinned.
  function pinnedPosition() {
    if (pinnedCell === null) {
      return emptyPin === null
        ? null
        : { column: emptyPin.column, row: emptyPin.row, cell: null };
    }
    var position = positionOf(pinnedCell);
    if (position !== null) {
      return { column: position.column, row: position.row, cell: pinnedCell };
    }
    return {
      column: pinnedCell.classList.contains("odr-sheet-column-header")
        ? pinnedCell.cellIndex - 1
        : null,
      row: pinnedRow === null ? null : rowOf(pinnedRow),
      cell: pinnedCell,
    };
  }

  // Pins the cell at a position, as a click on it does; null clears the pin.
  // False where the sheet holds no such cell.
  function pinAt(position) {
    if (position === null) {
      pin(-1, null, null);
      return true;
    }
    var cell = cellAt(position.column, position.row);
    if (cell === null) {
      if (!inGrid(position.column, position.row)) {
        return false;
      }
      hold(position.column, position.row);
      pin(-1, null, null);
      pinEmpty({ column: position.column, row: position.row });
      return true;
    }
    pin(rulerColumn(cell), cell.parentElement, cell);
    return true;
  }

  // Nothing a reader would see, so the cell beside it may spill over it.
  function isBlank(cell) {
    return (
      cell.textContent.trim() === "" &&
      cell.querySelector(":not(x-p):not(x-s)") === null
    );
  }

  // A row's cells by position, a covered one answering with the cell covering
  // it. Null past the sheet's last row.
  function rowCells(row) {
    var entry = indexed().rows.get(row);
    if (entry === undefined) {
      return null;
    }
    if (merged) {
      return entry.cells;
    }
    return Array.prototype.slice.call(entry.tr.cells, 1);
  }

  // The row's cells once each, with what `translate_sheet` states about them:
  // `max-width:0` where the column states a width, which is where it also
  // clips, and `nowrap` where the string may run past the cell.
  function rowState(row) {
    var cells = rowCells(row);
    if (cells === null) {
      return null;
    }
    var line = [];
    for (var i = 0; i < cells.length; ++i) {
      if (cells[i] === cells[i - 1]) {
        continue;
      }
      var style = getComputedStyle(cells[i]);
      line.push({
        cell: cells[i],
        blank: isBlank(cells[i]),
        sized: style.maxWidth === "0px",
        // a cell preserves its white space, so the shorthand reads `pre`
        nowrap: (style.textWrapMode || style.whiteSpace) === "nowrap",
      });
    }
    return line;
  }

  // The rows a `reflow` waits on, by label.
  var waiting = new Set();

  table.addEventListener("odr-chunk-near", function (event) {
    waiting.forEach(function (row) {
      var entry = indexed().rows.get(row);
      if (entry === undefined || event.target.contains(entry.tr)) {
        waiting.delete(row);
        if (entry !== undefined) {
          reflow(row);
        }
      }
    });
  });

  // The spill `translate_sheet` measured goes stale the moment a cell fills or
  // empties: its rule again, off the geometry the browser has. Offsets, not
  // rects: blink scales a rect by the body zoom, a `clip-path` is stated under
  // it.
  function reflow(row) {
    if (reflows !== null) {
      reflows.add(row);
      return true;
    }
    return reflowRows([row]);
  }

  // The rows `together` has yet to reflow, null outside of one.
  var reflows = null;

  // Runs @p work, which shows many values, with one reflow at its end.
  function together(work) {
    if (reflows !== null) {
      work();
      return;
    }
    reflows = new Set();
    try {
      work();
    } finally {
      var rows = Array.from(reflows);
      reflows = null;
      reflowRows(rows);
    }
  }

  // Reads every row before it writes one, so the browser lays out once. False
  // where the sheet holds none of them.
  function reflowRows(rows) {
    var spills = rows.map(spillsOf);
    spills.forEach(function (row) {
      (row || []).forEach(function (entry) {
        entry.cell.style.overflow = entry.overflow;
        entry.cell.style.clipPath = entry.clipPath;
      });
    });
    return spills.some(function (row) {
      return row !== null;
    });
  }

  // How far each cell of row @p row spills; none for a row that waits, null
  // for one the sheet does not hold.
  function spillsOf(row) {
    // a far chunk has no geometry: its rows wait until it is near
    var at = indexed().rows.get(row);
    var chunk = at === undefined ? null : at.tr.closest(".odr-chunk");
    // without lazy layout, the rows are in no chunk
    if (chunk !== null && !chunk.classList.contains("odr-chunk-near")) {
      waiting.add(row);
      return [];
    }
    var line = rowState(row);
    if (line === null) {
      return null;
    }

    // What each cell sees to its right: the next one showing something, or
    // the column stating no width that stops the spill before one.
    var bound = null;
    var stopped = false;
    for (var i = line.length - 1; i >= 0; --i) {
      line[i].bound = bound;
      line[i].stopped = stopped;
      if (!line[i].blank) {
        bound = line[i].cell;
        stopped = false;
      } else if (!line[i].sized) {
        bound = null;
        stopped = true;
      }
    }

    return line
      .filter(function (entry) {
        return entry.sized && entry.nowrap;
      })
      .map(function (entry) {
        var spill =
          entry.bound === null
            ? 0
            : entry.bound.offsetLeft -
              entry.cell.offsetLeft -
              entry.cell.offsetWidth;
        var visible = spill > 0.5 || (entry.bound === null && !entry.stopped);
        return {
          cell: entry.cell,
          overflow: visible ? "visible" : "hidden",
          clipPath: spill > 0.5 ? "inset(0 " + -spill + "px 0 0)" : "none",
        };
      });
  }

  // The run a write goes through, so its style survives; the cell itself
  // where it writes its string without one.
  function runOf(cell) {
    var box = boxOf(cell);
    while (
      box !== null &&
      box.childElementCount === 1 &&
      box.firstElementChild.tagName === "X-S"
    ) {
      box = box.firstElementChild;
    }
    return box;
  }

  // The text of a cell as an op states it: a line per block and per break.
  function textOf(node) {
    var text = "";
    var blocks = 0;
    for (
      var child = node.firstChild;
      child !== null;
      child = child.nextSibling
    ) {
      if (child.nodeType === Node.TEXT_NODE) {
        text += child.nodeValue;
      } else if (child.tagName === "BR") {
        text += "\n";
      } else if (child.nodeType === Node.ELEMENT_NODE) {
        if (child.tagName === "X-P" && blocks++ > 0) {
          text += "\n";
        }
        text += textOf(child);
      }
    }
    return text;
  }

  // What the page shows at a position, shaped the way an op states a value.
  function valueAt(column, row) {
    var cell = cellAt(column, row);
    if (cell === null) {
      return null;
    }
    var text = textOf(cell);
    var kind = cell.classList.contains("odr-value-type-float")
      ? "number"
      : cell.classList.contains("odr-value-type-date")
        ? "date"
        : cell.classList.contains("odr-value-type-time")
          ? "time"
          : null;
    if (kind !== null) {
      // a formatted number, a date and a time state their value, a plain
      // number is its text
      var stated = cell.getAttribute("data-odr-value");
      var number =
        stated !== null
          ? Number(stated)
          : kind === "number"
            ? toNumber(text)
            : NaN;
      if (Number.isFinite(number)) {
        return { type: kind, number: number, text: text };
      }
    }
    return text === "" ? { type: "empty" } : { type: "string", text: text };
  }

  // The expression a formula cell computes, as the file spells it. Null for a
  // cell holding none, and for a read-only render, which writes no scaffolding.
  function formulaAt(column, row) {
    var cell = cellAt(column, row);
    return cell === null ? null : cell.getAttribute("data-odr-formula");
  }

  // Shows @p value at a position, as a write leaves the cell, and reflows
  // the row around it.
  function showValue(column, row, value) {
    var cell = cellAt(column, row);
    if (cell === null) {
      return false;
    }
    lower();
    var run = runOf(cell);
    var blocks = cell.querySelectorAll(":scope > x-p");
    if (run === null && blocks.length === cell.childElementCount) {
      // the lines go into the first block, as the file writes them
      for (var i = 1; i < blocks.length; ++i) {
        blocks[i].remove();
      }
      run = runOf(cell);
    }
    if (run === null) {
      return false;
    }
    run.textContent = value.type === "empty" ? "" : value.text;
    cell.classList.toggle("odr-value-type-float", value.type === "number");
    cell.classList.toggle("odr-value-type-date", value.type === "date");
    cell.classList.toggle("odr-value-type-time", value.type === "time");
    if (value.number !== undefined) {
      cell.setAttribute("data-odr-value", String(value.number));
    } else {
      cell.removeAttribute("data-odr-value");
    }
    // a boolean and an error, which a formula reads as what they are
    if (value.type === "boolean" || value.type === "error") {
      cell.setAttribute("data-odr-type", value.type);
    } else {
      cell.removeAttribute("data-odr-type");
    }
    reflow(row);
    return true;
  }

  // Whether a `rowspan` starting above @p row reaches it, so an edge there
  // would cut a merge.
  function spanReaches(row) {
    if (!merged) {
      return false;
    }
    var cells = table.querySelectorAll("td[rowspan]");
    for (var i = 0; i < cells.length; ++i) {
      var top = rowOf(cells[i].parentElement);
      if (top < row && top + Number(cells[i].getAttribute("rowspan")) > row) {
        return true;
      }
    }
    return false;
  }

  // Labels every row again, @p move answering where one goes.
  function relabel(move) {
    var rows = bodyRows();
    for (var i = 0; i < rows.length; ++i) {
      var label = rowOf(rows[i]);
      var moved = move(label);
      if (moved !== label) {
        rows[i].cells[0].textContent = String(moved + 1);
      }
    }
    index = null;
  }

  function changed() {
    index = null;
    refresh();
    if (pinnedRow !== null && !table.contains(pinnedRow)) {
      pin(-1, null, null);
    } else {
      paintSelection();
    }
  }

  // Puts the rows of each of @p runs in at its index, the last run first as
  // `deleteRuns` answers them: where the row the label names is shown, or
  // after the one before it. Those two stand apart under a sort, where
  // @p after picks the one before.
  function restoreRuns(runs, after) {
    lower();
    runs = runs.slice().reverse();
    relabel(function (label) {
      runs.forEach(function (run) {
        if (label >= run.index) {
          label += run.rows.length;
        }
      });
      return label;
    });
    var shown = indexed().rows;
    var sorted = sortedLabels() !== null;
    runs.forEach(function (run) {
      contentRows += run.rows.length;
      putIn(run.index, run.rows, shown, sorted, after);
    });
    changed();
  }

  function restoreRows(row, rows, after) {
    restoreRuns([{ index: row, rows: rows }], after);
  }

  function putIn(row, rows, shown, sorted, after) {
    var at = shown.get(row + rows.length);
    // under a sort, what goes past the last row shows last too
    var before =
      at === undefined && after !== true && sorted
        ? undefined
        : shown.get(row - 1);
    if (after === true && before !== undefined) {
      at = undefined;
    }
    for (var i = 0; i < rows.length; ++i) {
      rows[i].cells[0].textContent = String(row + i + 1);
      if (at !== undefined) {
        at.tr.parentNode.insertBefore(rows[i], at.tr);
      } else if (before !== undefined) {
        before.tr.parentNode.insertBefore(rows[i], before.tr.nextSibling);
        before = { tr: rows[i] };
      } else {
        lastBody().appendChild(rows[i]);
      }
    }
  }

  // Inserts @p count unstyled rows at @p row. Returns null if the edit cuts a
  // merge or lies past the rendered rows.
  function insertRows(row, count, after) {
    if (row > lastRow() + 1 || spanReaches(row)) {
      return null;
    }
    var cols = head.querySelectorAll("col");
    var rows = [];
    for (var i = 0; i < count; ++i) {
      var tr = document.createElement("tr");
      var th = document.createElement("th");
      th.className = "odr-sheet-row-header";
      tr.appendChild(th);
      for (var column = 0; column <= lastColumn(); ++column) {
        var td = document.createElement("td");
        var width = cols[column + 1];
        td.style.cssText =
          (width !== undefined && width.style.width !== ""
            ? "max-width:0;"
            : "") + "white-space:nowrap";
        tr.appendChild(td);
      }
      rows.push(tr);
    }
    restoreRows(row, rows, after);
    return rows;
  }

  // Takes @p runs of rows away, the last one first, and moves the rows below
  // up. The runs with their `rows`, for `restoreRuns`; null where an edge
  // would cut a merge.
  function deleteRuns(runs) {
    var cuts = runs.some(function (run) {
      return spanReaches(run.index) || spanReaches(run.index + run.count);
    });
    if (cuts) {
      return null;
    }
    lower();
    var shown = indexed().rows;
    var taken = runs.map(function (run) {
      var rows = [];
      for (var at = run.index; at < run.index + run.count; ++at) {
        var entry = shown.get(at);
        if (entry !== undefined) {
          rows.push(entry.tr);
        }
      }
      return { index: run.index, rows: rows };
    });
    taken.forEach(function (run) {
      contentRows -= run.rows.length;
      run.rows.forEach(function (tr) {
        tr.remove();
      });
    });
    dropEmptyChunks();
    relabel(function (label) {
      runs.forEach(function (run) {
        if (label >= run.index + run.count) {
          label -= run.count;
        }
      });
      return label;
    });
    changed();
    return taken;
  }

  function deleteRows(row, count) {
    var taken = deleteRuns([{ index: row, count: count }]);
    return taken === null ? null : taken[0].rows;
  }

  // The letters naming the column @p index, `A` for 0.
  function columnName(index) {
    var name = "";
    for (var n = index + 1; n > 0; n = Math.floor((n - 1) / 26)) {
      name = String.fromCharCode(65 + ((n - 1) % 26)) + name;
    }
    return name;
  }

  // The headers of the columns, the corner left out.
  function columnHeaders() {
    return Array.prototype.slice.call(headerRow.cells, 1);
  }

  function addSortControl(header) {
    var control = document.createElement("span");
    control.className = "odr-sheet-sort";
    header.appendChild(control);
  }

  // Whether a `colspan` starting left of @p column reaches it, so an edge
  // there would cut a merge.
  function colspanReaches(column) {
    var cells = table.querySelectorAll("td[colspan]");
    for (var i = 0; i < cells.length; ++i) {
      var left = positionOf(cells[i]).column;
      if (
        left < column &&
        left + Number(cells[i].getAttribute("colspan")) > column
      ) {
        return true;
      }
    }
    return false;
  }

  // States every column's letters again, and moves what a sort and the pin
  // hold by the place of a header, after @p count columns from @p column on
  // went in or out.
  function columnsChanged(column, count, inserted) {
    index = null;
    refresh();
    columnHeaders().forEach(function (header, at) {
      var letters = header.firstChild;
      if (letters === null || letters.nodeType !== Node.TEXT_NODE) {
        letters = header.insertBefore(
          document.createTextNode(""),
          header.firstChild,
        );
      }
      letters.nodeValue = columnName(at);
      var control = header.querySelector(".odr-sheet-sort");
      if (control !== null) {
        control.setAttribute("title", "sort by column " + columnName(at));
      }
    });
    // `sortedColumn` is the header's place, the corner being 0
    var sorted = sortedColumn - 1;
    if (sorted >= column + (inserted ? 0 : count)) {
      sortedColumn += inserted ? count : -count;
    } else if (sorted >= column && !inserted) {
      sortedColumn = -1;
      sortedDirection = 0;
    }
    if (pinnedCell !== null && !table.contains(pinnedCell)) {
      pin(-1, null, null);
      return;
    }
    if (pinnedColumn >= 0) {
      pinnedColumn = rulerColumn(pinnedCell);
    }
    paint();
    paintSelection();
  }

  // Puts a `<col>` of each of the widths of @p slice into every table, and
  // its headers and cells in at @p column: a cell goes before the first one
  // of its row at or right of the column.
  function restoreColumns(column, slice) {
    lower();
    [head].concat(Array.prototype.slice.call(chunks)).forEach(function (part) {
      var cols = part.querySelectorAll("col");
      var nextCol = cols[column + 1] || null;
      slice.widths.forEach(function (width) {
        var col = document.createElement("col");
        col.style.width = width;
        cols[0].parentNode.insertBefore(
          col,
          nextCol === null ? cols[cols.length - 1].nextSibling : nextCol,
        );
      });
    });
    slice.widths.forEach(function (width) {
      widen(parseFloat(width));
    });
    var nextHeader = columnHeaders()[column] || null;
    var places = slice.cells.map(function (entry) {
      var next = null;
      for (var i = 1; i < entry.tr.cells.length && next === null; ++i) {
        var at = positionOf(entry.tr.cells[i]);
        if (at !== null && at.column >= column) {
          next = entry.tr.cells[i];
        }
      }
      return next;
    });
    slice.headers.forEach(function (header) {
      headerRow.insertBefore(header, nextHeader);
    });
    slice.cells.forEach(function (entry, i) {
      entry.tds.forEach(function (td) {
        entry.tr.insertBefore(td, places[i]);
      });
    });
    columnsChanged(column, slice.headers.length, true);
  }

  // @p count empty columns from @p column on, the columns right of it moved
  // on. A new column is as wide as Excel's default one, because every table
  // of the sheet has to state it, and its cells have no style. Null where the
  // edge would cut a merge, or lies past the rendered columns.
  function insertColumns(column, count, width) {
    if (column > lastColumn() + 1 || colspanReaches(column)) {
      return null;
    }
    var slice = { widths: [], headers: [], cells: [] };
    for (var i = 0; i < count; ++i) {
      slice.widths.push(width === undefined ? "64px" : width);
      var header = document.createElement("th");
      header.className = "odr-sheet-column-header";
      if (!merged) {
        addSortControl(header);
      }
      slice.headers.push(header);
    }
    var rows = bodyRows();
    for (var r = 0; r < rows.length; ++r) {
      var tds = [];
      for (var j = 0; j < count; ++j) {
        var td = document.createElement("td");
        td.style.cssText = "max-width:0;white-space:nowrap";
        tds.push(td);
      }
      slice.cells.push({ tr: rows[r], tds: tds });
    }
    restoreColumns(column, slice);
    return slice;
  }

  // Takes the columns from @p column on away, @p count of them at most, and
  // moves the columns right of them back. What was taken, for
  // `restoreColumns`; null where an edge would cut a merge.
  function deleteColumns(column, count) {
    if (colspanReaches(column) || colspanReaches(column + count)) {
      return null;
    }
    lower();
    var end = Math.min(column + count, lastColumn() + 1);
    var headers = columnHeaders();
    var slice = { widths: [], headers: [], cells: [] };
    var headCols = head.querySelectorAll("col");
    for (var at = column; at < end; ++at) {
      var width = getComputedStyle(headCols[at + 1]).width;
      if (parseFloat(width) === 0) {
        var style = getComputedStyle(headers[at]);
        width =
          parseFloat(style.width) +
          parseFloat(style.paddingLeft) +
          parseFloat(style.paddingRight) +
          "px";
      }
      slice.widths.push(width);
      slice.headers.push(headers[at]);
    }
    [head].concat(Array.prototype.slice.call(chunks)).forEach(function (part) {
      var cols = part.querySelectorAll("col");
      for (var c = end; c > column; --c) {
        cols[c].remove();
      }
    });
    slice.widths.forEach(function (width) {
      widen(-parseFloat(width));
    });
    var rows = bodyRows();
    for (var r = 0; r < rows.length; ++r) {
      var tr = rows[r];
      var tds = [];
      for (var i = 1; i < tr.cells.length; ++i) {
        var position = positionOf(tr.cells[i]);
        if (
          position !== null &&
          position.column >= column &&
          position.column < end
        ) {
          tds.push(tr.cells[i]);
        }
      }
      slice.cells.push({ tr: tr, tds: tds });
    }
    slice.headers.forEach(function (node) {
      node.remove();
    });
    slice.cells.forEach(function (entry) {
      entry.tds.forEach(function (td) {
        td.remove();
      });
    });
    columnsChanged(column, end - column, false);
    return slice;
  }

  // ------------------------------------------------------------------- grid
  // The empty grid past the content, up to the format's last row and column
  // (`spreadsheet-editing.md`). Drawn, not written: gridlines are
  // backgrounds, and only the labels in view are elements.

  function cellWidth() {
    return defaultSize[0];
  }

  function cellHeight() {
    return defaultSize[1];
  }

  function contentColumns() {
    return lastColumn() + 1;
  }

  // The right edge of the last column, in the sheet's own pixels.
  function contentWidth() {
    var headers = columnHeaders();
    var last = headers[headers.length - 1];
    return last === undefined
      ? head.offsetWidth
      : last.offsetLeft + last.offsetWidth;
  }

  function gutterWidth() {
    return headerRow.cells[0].offsetWidth;
  }

  // Whether the position is an empty cell the grid draws.
  function inGrid(column, row) {
    if (
      !gridOn ||
      column < 0 ||
      row < 0 ||
      column !== Math.floor(column) ||
      row !== Math.floor(row)
    ) {
      return false;
    }
    var pastColumns = column >= contentColumns();
    var pastRows = row >= contentRows;
    if (!pastColumns && !pastRows) {
      return false;
    }
    return (
      (!pastColumns || (growsRight && column < maximum[0])) &&
      (!pastRows ||
        (growsDown &&
          row < maximum[1] &&
          belowTop() + (row - contentRows + 1) * cellHeight() <= heightLimit))
    );
  }

  // The row numbers past the content outgrow the gutter the content needed:
  // it widens to the widest in view, as a desktop application's does, and
  // never narrows back. True where it widened.
  function fitGutter(label) {
    layers.measure.textContent = label;
    var needed = Math.ceil(layers.measure.offsetWidth) + 8;
    var current = gutterWidth();
    if (needed <= current) {
      return false;
    }
    table.style.setProperty("--odr-sheet-gutter", needed + "px");
    widen(needed - current);
    return true;
  }

  // Grows the grid to hold the cell at @p column, @p row, which `inGrid`
  // allows.
  function hold(column, row) {
    extraColumns = Math.max(extraColumns, column - contentColumns() + 1);
    extraRows = Math.max(extraRows, row - contentRows + 1);
    layout();
  }

  // Calls @p visit with each row of the content between @p top and @p bottom
  // and the row's top. Only the chunks there are read: a far chunk's rows
  // are not laid out, and asking for their geometry would lay them out.
  function rowsBetween(top, bottom, visit) {
    for (var i = 0; i < chunks.length; ++i) {
      var chunkTop = chunks[i].offsetTop;
      if (chunkTop + chunks[i].offsetHeight <= top) {
        continue;
      }
      if (chunkTop > bottom) {
        return;
      }
      var rows = chunks[i].querySelectorAll(":scope>tbody>tr");
      for (var j = 0; j < rows.length; ++j) {
        var y = chunkTop + rows[j].offsetTop;
        if (y > bottom) {
          return;
        }
        if (y + rows[j].offsetHeight > top) {
          visit(rows[j], y);
        }
      }
    }
  }

  function element(name, className) {
    var created = document.createElement(name);
    created.className = className;
    return created;
  }

  function buildGrid() {
    var below = element("div", "odr-sheet-grid-below");
    var belowLines = element("div", "odr-sheet-grid-lines");
    var belowColumns = element("div", "odr-sheet-grid-columns");
    var belowContent = element("div", "odr-sheet-grid-content");
    var gutter = element("div", "odr-sheet-grid-gutter");
    below.appendChild(belowLines);
    below.appendChild(belowColumns);
    below.appendChild(belowContent);
    below.appendChild(gutter);
    var right = element("div", "odr-sheet-grid-right");
    var ruler = element("div", "odr-sheet-grid-ruler");
    // labels, not content: search and read-aloud pass over them
    gutter.setAttribute("aria-hidden", "true");
    ruler.setAttribute("aria-hidden", "true");
    var mark = element("div", "odr-sheet-grid-pin");
    var measure = element("span", "odr-sheet-grid-measure");
    gutter.appendChild(measure);
    table.appendChild(below);
    table.appendChild(right);
    table.insertBefore(ruler, head.nextSibling);
    table.appendChild(mark);
    return {
      below: below,
      belowColumns: belowColumns,
      belowContent: belowContent,
      gutter: gutter,
      right: right,
      ruler: ruler,
      mark: mark,
      measure: measure,
      rowLabels: [],
      columnLabels: [],
      rowLines: [],
    };
  }

  // Reuses the first @p count children of @p list, making more as needed.
  function reuse(list, parent, count, className) {
    while (list.length < count) {
      list.push(parent.appendChild(element("div", className)));
    }
    for (var i = 0; i < list.length; ++i) {
      list[i].style.display = i < count ? "" : "none";
    }
  }

  // Where the sheet is in view, in its own pixels: a zoom on the body scales
  // both the rect and the scroll, so the ratio of the two takes it out.
  function view() {
    var box = table.getBoundingClientRect();
    var factor = table.offsetWidth > 0 ? box.width / table.offsetWidth : 1;
    if (!(factor > 0)) {
      factor = 1;
    }
    return {
      left: -box.left / factor,
      top: -box.top / factor,
      right: (window.innerWidth - box.left) / factor,
      bottom: (window.innerHeight - box.top) / factor,
      factor: factor,
      box: box,
    };
  }

  // The top of the first row past the content.
  function belowTop() {
    return layers.below.offsetTop;
  }

  // The top and height of row @p row, in the sheet's own pixels; null for a
  // row the page has not laid out.
  function rowBox(row) {
    if (row >= contentRows) {
      return {
        top: belowTop() + (row - contentRows) * cellHeight(),
        height: cellHeight(),
      };
    }
    var entry = indexed().rows.get(row);
    if (entry === undefined) {
      return null;
    }
    return {
      top: entry.tr.offsetTop + entry.tr.offsetParent.offsetTop,
      height: entry.tr.offsetHeight,
    };
  }

  function columnBox(column) {
    var columns = contentColumns();
    if (column >= columns) {
      return {
        left: contentWidth() + (column - columns) * cellWidth(),
        width: cellWidth(),
      };
    }
    var header = headerRow.cells[column + 1];
    return { left: header.offsetLeft, width: header.offsetWidth };
  }

  /// Where column @p column starts and ends on screen: its cell in row
  /// @p row, where no merge spans it, else its header; past the last one by
  /// the grid's cell width.
  function columnEdges(column, row) {
    var columns = contentColumns();
    if (column < columns) {
      var cell = merged ? null : cellAt(column, row);
      var rect = (cell || headerRow.cells[column + 1]).getBoundingClientRect();
      return { start: rect.left, end: rect.right };
    }
    var last = headerRow.cells[columns].getBoundingClientRect();
    var width = cellWidth() * view().factor;
    var start = last.right + (column - columns) * width;
    return { start: start, end: start + width };
  }

  /// Where row @p row starts and ends on screen; null for a row the page
  /// has not laid out.
  function rowEdges(row) {
    var entry = indexed().rows.get(row);
    if (entry !== undefined) {
      var rect = entry.tr.getBoundingClientRect();
      return { start: rect.top, end: rect.bottom };
    }
    if (layers === null || row < contentRows) {
      return null;
    }
    var box = rowBox(row);
    var shown = view();
    var top = shown.box.top + box.top * shown.factor;
    return { start: top, end: top + box.height * shown.factor };
  }

  /// Where columns @p columns and rows @p rows, each `[first, last]`, show
  /// on screen, cut at what the page can show; null where a row of them is
  /// not laid out.
  function rectOf(columns, rows) {
    // a sheet drawn without the grid knows no extent but what it renders
    var reached = reach();
    var lastColumnShown = Math.max(reached.column, lastColumn());
    var lastRowShown = Math.max(reached.row, lastRow());
    var top = rowEdges(Math.min(rows[0], lastRowShown));
    var bottom = rowEdges(Math.min(rows[1], lastRowShown));
    if (top === null || bottom === null) {
      return null;
    }
    var row = Math.min(rows[0], lastRowShown);
    var left = columnEdges(Math.min(columns[0], lastColumnShown), row);
    var right = columnEdges(Math.min(columns[1], lastColumnShown), row);
    // a sort may show the later row first
    var start = Math.min(top.start, bottom.start);
    return {
      left: left.start,
      top: start,
      width: right.end - left.start,
      height: Math.max(top.end, bottom.end) - start,
    };
  }

  function placeMark() {
    var mark = layers.mark;
    var row = emptyPin === null ? null : rowBox(emptyPin.row);
    if (row === null) {
      mark.style.display = "none";
      return;
    }
    var column = columnBox(emptyPin.column);
    mark.style.display = "";
    mark.style.left = column.left + "px";
    mark.style.top = row.top + "px";
    mark.style.width = column.width + "px";
    mark.style.height = row.height + "px";
  }

  function pinEmpty(position) {
    emptyPin = position;
    if (position !== null) {
      activate(api);
    }
    if (layers !== null) {
      placeMark();
    }
  }

  // Lays the layers out for the extent the grid has grown to, and writes the
  // labels and lines in view.
  function layout() {
    if (layers === null) {
      return;
    }
    var width = cellWidth();
    var height = cellHeight();
    var content = contentWidth();
    var extraWidth = extraColumns * width;
    var gutter = gutterWidth();
    var below = layers.below;

    below.style.display = extraRows > 0 ? "" : "none";
    below.style.width = content + extraWidth + "px";
    below.style.height = extraRows * height + "px";
    table.style.setProperty("--odr-grid-width", width + "px");
    table.style.setProperty("--odr-grid-height", height + "px");
    layers.belowColumns.style.left = content + "px";
    layers.belowColumns.style.width = extraWidth + "px";
    layers.belowContent.style.left = gutter + "px";
    layers.belowContent.style.width = content - gutter + "px";
    // a line on the left of each column of the content, as its cells draw one
    var stops = [];
    columnHeaders().forEach(function (header) {
      var x = header.offsetLeft - gutter;
      stops.push(
        "linear-gradient(var(--odr-sheet-line),var(--odr-sheet-line)) " +
          x +
          "px 0/1px 100% no-repeat",
      );
    });
    layers.belowContent.style.background = stops.join(",");
    layers.gutter.style.width = gutter + "px";

    var rowsTop = head.offsetTop + head.offsetHeight;
    var right = layers.right;
    right.style.display = extraColumns > 0 ? "" : "none";
    right.style.left = content + "px";
    right.style.top = rowsTop + "px";
    right.style.width = extraWidth + "px";
    right.style.height = Math.max(0, belowTop() - rowsTop) + "px";

    var ruler = layers.ruler;
    ruler.style.display = extraColumns > 0 ? "" : "none";
    ruler.style.marginLeft = content + "px";
    ruler.style.width = extraWidth + "px";
    ruler.style.height = head.offsetHeight + "px";
    ruler.style.marginTop = -head.offsetHeight + "px";

    labels();
    placeMark();
  }

  // The row numbers and column letters in view, and the lines beside the
  // content's rows in view.
  function labels() {
    var at = view();
    // half a screen past the view on every side, so a quick scroll shows none
    // missing before the next layout
    var marginX = (at.right - at.left) / 2;
    var marginY = (at.bottom - at.top) / 2;
    at = {
      left: at.left - marginX,
      right: at.right + marginX,
      top: at.top - marginY,
      bottom: at.bottom + marginY,
    };
    var width = cellWidth();
    var height = cellHeight();
    var top = belowTop();

    var firstRow = Math.max(0, Math.floor((at.top - top) / height));
    var endRow = Math.min(extraRows, Math.ceil((at.bottom - top) / height));
    var rowCount = Math.max(0, endRow - firstRow);
    reuse(layers.rowLabels, layers.gutter, rowCount, "odr-sheet-grid-label");
    for (var i = 0; i < rowCount; ++i) {
      var label = layers.rowLabels[i];
      label.style.top = (firstRow + i) * height + "px";
      label.style.height = height + "px";
      label.textContent = String(contentRows + firstRow + i + 1);
    }
    var widest = String(contentRows + firstRow + rowCount);
    if (rowCount > 0 && fitGutter(widest)) {
      refresh();
    }

    var content = contentWidth();
    var columns = contentColumns();
    var firstColumn = Math.max(0, Math.floor((at.left - content) / width));
    var endColumn = Math.min(
      extraColumns,
      Math.ceil((at.right - content) / width),
    );
    var columnCount = Math.max(0, endColumn - firstColumn);
    reuse(
      layers.columnLabels,
      layers.ruler,
      columnCount,
      "odr-sheet-grid-label",
    );
    for (var j = 0; j < columnCount; ++j) {
      var letters = layers.columnLabels[j];
      letters.style.left = (firstColumn + j) * width + "px";
      letters.style.width = width + "px";
      letters.textContent = columnName(columns + firstColumn + j);
    }

    // beside the content, a line on top of each row in view
    var lines = [];
    var rowsTop = layers.right.offsetTop;
    if (extraColumns > 0) {
      rowsBetween(at.top, at.bottom, function (tr, y) {
        lines.push(y - rowsTop);
      });
    }
    reuse(
      layers.rowLines,
      layers.right,
      lines.length,
      "odr-sheet-grid-row-line",
    );
    for (var m = 0; m < lines.length; ++m) {
      layers.rowLines[m].style.top = lines[m] + "px";
    }
  }

  // Keeps two screens of grid past what the reader sees, up to the format's
  // last row and column: a fling stops at the edge only until the next look.
  function grow() {
    var at = view();
    var screenWidth = window.innerWidth / at.factor;
    var screenHeight = window.innerHeight / at.factor;
    if (growsRight) {
      var wanted = Math.ceil(
        (at.right + 2 * screenWidth - contentWidth()) / cellWidth(),
      );
      extraColumns = Math.max(
        0,
        Math.min(maximum[0] - contentColumns(), Math.max(extraColumns, wanted)),
      );
    }
    if (growsDown) {
      var needed = Math.ceil(
        (at.bottom + 2 * screenHeight - belowTop()) / cellHeight(),
      );
      extraRows = Math.max(
        0,
        Math.min(
          maximum[1] - contentRows,
          Math.floor((heightLimit - belowTop()) / cellHeight()),
          Math.max(extraRows, needed),
        ),
      );
    }
  }

  var scheduled = 0;
  function refresh() {
    if (!gridOn || scheduled !== 0) {
      return;
    }
    // a timer, not a frame: a page in the background gets few frames
    scheduled = setTimeout(function () {
      scheduled = 0;
      if (gridOn) {
        grow();
        layout();
      }
    }, 30);
  }

  // The empty cell under a click, or null.
  function gridCellAt(event) {
    var at = view();
    var x = (event.clientX - at.box.left) / at.factor;
    var y = (event.clientY - at.box.top) / at.factor;
    var column = null;
    if (x >= contentWidth()) {
      column =
        contentColumns() + Math.floor((x - contentWidth()) / cellWidth());
    } else {
      var headers = columnHeaders();
      for (var i = 0; i < headers.length; ++i) {
        if (x < headers[i].offsetLeft + headers[i].offsetWidth) {
          column = i;
          break;
        }
      }
    }
    var row = null;
    if (y >= belowTop()) {
      row = contentRows + Math.floor((y - belowTop()) / cellHeight());
    } else {
      rowsBetween(y, y, function (tr) {
        row = row === null ? rowOf(tr) : row;
      });
    }
    return column === null || row === null || !inGrid(column, row)
      ? null
      : { column: column, row: row };
  }

  function clicked(event) {
    var position = gridCellAt(event);
    if (position !== null) {
      pinAt(position);
    }
  }

  function setGrid(enabled) {
    var next =
      Boolean(enabled) &&
      extent !== null &&
      maximum !== null &&
      defaultSize !== null;
    if (next === gridOn) {
      return gridOn;
    }
    gridOn = next;
    if (gridOn) {
      if (layers === null) {
        layers = buildGrid();
        layers.below.addEventListener("click", clicked);
        layers.right.addEventListener("click", clicked);
      }
      table.classList.add("odr-sheet-grid");
      grow();
      layout();
    } else {
      table.classList.remove("odr-sheet-grid");
      pinEmpty(null);
    }
    return gridOn;
  }

  // Goes to a cell, the empty grid included: it grows to hold it, pins it and
  // scrolls it into view. False for a position the grid does not reach.
  function goToCell(column, row) {
    if (!pinAt({ column: column, row: row })) {
      return false;
    }
    reveal(column, row);
    return true;
  }

  function reveal(column, row) {
    var target = cellAt(column, row) || layers.mark;
    // the headers stick over what scrolls under them
    target.style.scrollMargin =
      headerRow.offsetHeight + "px 0 0 " + gutterWidth() + "px";
    target.scrollIntoView({ block: "nearest", inline: "nearest" });
    target.style.scrollMargin = "";
    refresh();
  }

  // An edit past the content needs a `td`: the columns and rows up to it are
  // made as an insert makes them, at the grid's size (`spreadsheet-editing.md`
  // decision 14). Within a budget, because a jump far out would make a cell
  // for every row and column on the way.
  var materializeBudget = 200000;

  // What `unmaterialize` takes away again, or null past the budget, a merge
  // or the grid.
  function materialize(column, row) {
    if (!inGrid(column, row)) {
      return null;
    }
    var columns = contentColumns();
    var addColumns = Math.max(0, column - columns + 1);
    var addRows = Math.max(0, row - contentRows + 1);
    var cells = addColumns * contentRows + addRows * (columns + addColumns);
    if (cells > materializeBudget) {
      return null;
    }
    var made = {
      columnsAt: columns,
      columns: null,
      columnCount: addColumns,
      rowsAt: contentRows,
      rows: null,
      rowCount: addRows,
    };
    if (addColumns > 0) {
      made.columns = insertColumns(columns, addColumns, cellWidth() + "px");
      if (made.columns === null) {
        return null;
      }
    }
    if (addRows > 0) {
      made.rows = insertRows(made.rowsAt, addRows);
      if (made.rows === null) {
        unmaterialize(made);
        return null;
      }
      made.rows.forEach(function (tr) {
        tr.style.height = cellHeight() + "px";
      });
    }
    pinEmpty(null);
    layout();
    return made;
  }

  // Takes what `materialize` made away, keeping it for `rematerialize`. A
  // cell pinned there stays pinned, as the empty cell of the grid.
  function unmaterialize(made) {
    var at = pinnedPosition();
    if (made.rows !== null) {
      made.rows = deleteRows(made.rowsAt, made.rowCount);
    }
    if (made.columns !== null) {
      made.columns = deleteColumns(made.columnsAt, made.columnCount);
    }
    if (at !== null && at.cell !== null && pinnedCell === null) {
      pinAt(at);
    }
    layout();
  }

  function rematerialize(made) {
    var at = emptyPin;
    if (made.columns !== null) {
      restoreColumns(made.columnsAt, made.columns);
    }
    if (made.rows !== null) {
      restoreRows(made.rowsAt, made.rows);
    }
    if (at !== null && cellAt(at.column, at.row) !== null) {
      pinAt(at);
    }
    layout();
  }

  // The last column and row the page can show: the format's, short of the
  // browser's height limit, where the grid is drawn; else the content's.
  function reach() {
    var column = contentColumns() - 1;
    var row = contentRowCount() - 1;
    if (gridOn && growsRight) {
      column = maximum[0] - 1;
    }
    if (gridOn && growsDown) {
      var below = layers === null ? 0 : belowTop();
      row = Math.min(
        maximum[1] - 1,
        contentRows - 1 + Math.floor((heightLimit - below) / cellHeight()),
      );
    }
    return { column: column, row: row };
  }

  // The rows and columns the page writes, the grid past them.
  function contentExtent() {
    return { columns: contentColumns(), rows: contentRowCount() };
  }

  // A page without the grid states no extent: its rows are the ones it holds.
  function contentRowCount() {
    return extent === null ? lastRow() + 1 : contentRows;
  }

  window.addEventListener("scroll", refresh, { passive: true });
  window.addEventListener("load", refresh);
  window.addEventListener("resize", refresh);
  table.addEventListener("odr-chunk-filled", refresh);
  setGrid(true);

  // What the script beside this one, and a host, ask of the sheet: positions
  // the way an op names them, and the pin. `spreadsheet-editing.md` decision 8.
  var api = {
    table: table,
    refresh: refresh,
    cellAt: cellAt,
    positionOf: positionOf,
    pinned: pinnedPosition,
    pin: pinAt,
    lower: lower,
    valueAt: valueAt,
    formulaAt: formulaAt,
    showValue: showValue,
    reflow: reflow,
    reflowRows: reflowRows,
    together: together,
    selection: selectionOf,
    select: select,
    rectOf: rectOf,
    selectedCells: selectedCells,
    selectedRows: selectedRows,
    rowBeside: rowBeside,
    insertRows: insertRows,
    deleteRows: deleteRows,
    restoreRows: restoreRows,
    deleteRuns: deleteRuns,
    restoreRuns: restoreRuns,
    insertColumns: insertColumns,
    deleteColumns: deleteColumns,
    restoreColumns: restoreColumns,
    setGrid: setGrid,
    hasGrid: function () {
      return gridOn;
    },
    goToCell: goToCell,
    inGrid: inGrid,
    extent: contentExtent,
    reach: reach,
    materialize: materialize,
    unmaterialize: unmaterialize,
    rematerialize: rematerialize,
  };

  table.addEventListener("mouseover", function (event) {
    var column = rulerColumn(event.target.closest("td,th"));
    if (column !== hovered) {
      hovered = column;
      paint();
    }
  });

  table.addEventListener("mouseleave", function () {
    hovered = -1;
    paint();
  });

  /// Whether the sheet is in the mode that writes cells. The editor is a
  /// script of its own, and a read-only view carries none of it.
  function editingEnabled() {
    return (
      odr.editing !== undefined &&
      typeof odr.editing.isEnabled === "function" &&
      odr.editing.isEnabled()
    );
  }

  table.addEventListener("click", function (event) {
    // Selecting inside what is raised must not put the cell back.
    if (raisedContent !== null && raisedContent.contains(event.target)) {
      return;
    }

    var cell = event.target.closest("td,th");
    if (cell === null) {
      return;
    }

    if (event.shiftKey && cell.tagName === "TD" && select(positionOf(cell))) {
      return;
    }

    // the click that ends a drag lands on a cell the drag already selected
    if (dragged) {
      dragged = false;
      return;
    }

    if (cell === pinnedCell && focus !== null) {
      focus = null;
      paintSelection();
      return;
    }

    // Clicking what is pinned clears it - but `detail` counts the clicks, and
    // the second of a double click is the reader selecting a word. Clearing
    // the pin under that flickers the border off again. A cell in an edited
    // sheet holds its pin too, because the editor opens over that cell and
    // reads it. A header opens none, so it still clears.
    if (cell === pinnedCell) {
      var takenByEditor = editingEnabled() && cell.tagName === "TD";
      if (event.detail <= 1 && !takenByEditor) {
        pin(-1, null, null);
      }
      return;
    }

    if (cell.classList.contains("odr-sheet-column-header")) {
      pin(rulerColumn(cell), null, cell);
    } else if (cell.classList.contains("odr-sheet-row-header")) {
      pin(-1, cell.parentElement, cell);
    } else if (cell.classList.contains("odr-sheet-corner")) {
      pin(-1, null, null);
    } else {
      pin(rulerColumn(cell), cell.parentElement, cell);
    }
  });

  // A mouse drawn across cells spans a selection, and within one cell selects
  // its text; a touch scrolls.
  var dragFrom = null;
  var dragged = false;
  table.addEventListener("pointerdown", function (event) {
    var cell = event.target.closest("td");
    dragged = false;
    dragFrom =
      event.pointerType === "mouse" &&
      event.button === 0 &&
      !event.shiftKey &&
      cell !== null
        ? cell
        : null;
  });
  table.addEventListener("pointermove", function (event) {
    if (dragFrom === null || (event.buttons & 1) === 0) {
      dragFrom = null;
      return;
    }
    var cell = event.target.closest("td");
    if (cell === null || (cell === dragFrom && focus === null)) {
      return;
    }
    if (pinnedCell !== dragFrom) {
      pin(rulerColumn(dragFrom), dragFrom.parentElement, dragFrom);
    }
    event.preventDefault();
    window.getSelection().removeAllRanges();
    table.classList.add("odr-sheet-dragging");
    dragged = true;
    select(positionOf(cell));
  });
  function endDrag() {
    dragFrom = null;
    table.classList.remove("odr-sheet-dragging");
  }
  document.addEventListener("pointerup", endDrag);
  document.addEventListener("pointercancel", endDrag);

  // The canvas around the sheet included, the editor over a cell not.
  document.addEventListener("click", function (event) {
    if (
      event.target.closest(".odr-sheet") !== table &&
      event.target.closest(".odr-sheet-editor") === null
    ) {
      pin(-1, null, null);
    }
  });

  // Navigation, not editing: a read-only sheet has a pin to clear.
  if (odr.takesKeys("navigation")) {
    document.addEventListener("keydown", function (event) {
      if (event.key === "Escape") {
        pin(-1, null, null);
      }
    });
  }

  var arrows = {
    ArrowUp: [0, -1],
    ArrowDown: [0, 1],
    ArrowLeft: [-1, 0],
    ArrowRight: [1, 0],
  };

  /// Whether a key at @p target types into a field the page or the host owns.
  function typingIn(target) {
    return (
      target !== null &&
      (target.isContentEditable ||
        /^(INPUT|TEXTAREA|SELECT)$/.test(target.tagName))
    );
  }

  /// Whether the cell at a position shows anything; the grid past the
  /// content shows nothing.
  function isFilled(column, row) {
    var cell = cellAt(column, row);
    return cell !== null && cell.textContent.trim() !== "";
  }

  /// Where Ctrl with an arrow lands from @p at, as in a desktop application:
  /// from a filled cell to the last filled one before a gap, else to the
  /// next filled one, else to the edge the page reaches. Past the content
  /// nothing is filled, so the walk stops there and goes to the edge.
  function jumpTarget(at, step) {
    var content = contentExtent();
    var edge = reach();
    function inside(column, row) {
      return (
        column >= 0 && row >= 0 && column <= edge.column && row <= edge.row
      );
    }
    // `row` is a place, as the sheet shows the rows
    function filled(column, row) {
      return isFilled(column, rowAt(row));
    }
    var column = at.column + step[0];
    var row = placeOf(at.row) + step[1];
    if (!inside(column, row)) {
      return { column: at.column, row: at.row };
    }
    if (isFilled(at.column, at.row) && filled(column, row)) {
      while (
        inside(column + step[0], row + step[1]) &&
        filled(column + step[0], row + step[1])
      ) {
        column += step[0];
        row += step[1];
      }
      return { column: column, row: rowAt(row) };
    }
    while (!filled(column, row)) {
      var past =
        (step[0] > 0 && column >= content.columns) ||
        (step[1] > 0 && row >= content.rows);
      if (past || !inside(column + step[0], row + step[1])) {
        return {
          column: step[0] > 0 ? edge.column : column,
          row: rowAt(step[1] > 0 ? edge.row : row),
        };
      }
      column += step[0];
      row += step[1];
    }
    return { column: column, row: rowAt(row) };
  }

  /// Ctrl or Cmd with an arrow, Home or End jumps the pin; true where the key
  /// was one of them.
  function jumpKey(event, from) {
    var to;
    if (arrows[event.key] !== undefined) {
      to = jumpTarget(from, arrows[event.key]);
    } else if (event.key === "Home") {
      to = { column: 0, row: rowAt(0) };
    } else if (event.key === "End") {
      var content = contentExtent();
      to = { column: content.columns - 1, row: rowAt(content.rows - 1) };
    } else {
      return false;
    }
    if (event.shiftKey) {
      widenTo(to);
    } else {
      goToCell(to.column, to.row);
    }
    return true;
  }

  function widenTo(position) {
    if (!select(position)) {
      return false;
    }
    reveal(position.column, position.row);
    return true;
  }

  /// The arrows and Tab move the pin, read-only or not; Shift with an arrow
  /// widens the selection. A move the sheet cannot make is raised as
  /// `odr-sheet-move-refused` for the editor, which knows the cut.
  function navigationKey(event) {
    if (event.altKey || typingIn(event.target)) {
      return;
    }
    var at = pinnedPosition();
    if (at === null || at.column === null || at.row === null) {
      return;
    }
    var from = event.shiftKey && focus !== null ? focus : at;
    if (event.ctrlKey || event.metaKey) {
      if (!jumpKey(event, from)) {
        return;
      }
    } else {
      var step =
        arrows[event.key] ||
        (event.key === "Tab" ? [event.shiftKey ? -1 : 1, 0] : null);
      if (step === null) {
        return;
      }
      var widens = event.shiftKey && event.key !== "Tab";
      var base = widens ? from : at;
      var to = {
        column: base.column + step[0],
        row: step[1] === 0 ? base.row : rowBeside(base.row, step[1]),
      };
      if (!(widens ? widenTo(to) : goToCell(to.column, to.row))) {
        table.dispatchEvent(
          new CustomEvent("odr-sheet-move-refused", { detail: to }),
        );
      }
    }
    event.stopPropagation();
    event.preventDefault();
  }

  if (odr.takesKeys("navigation")) {
    document.addEventListener("keydown", navigationKey, true);
  }

  /// A cell's text for the clipboard, quoted where it holds a tab, a line or
  /// a quote, as spreadsheets paste it.
  function clipboardText(cell) {
    var text = textOf(cell);
    return /[\t\n"]/.test(text) ? '"' + text.replace(/"/g, '""') + '"' : text;
  }

  // Copying with nothing selected but cells copies them, tab-separated; text
  // the reader selected is the browser's to copy.
  document.addEventListener("copy", function (event) {
    var range = selectionOf();
    var selection = window.getSelection();
    if (
      range === null ||
      (selection !== null && !selection.isCollapsed) ||
      typingIn(event.target)
    ) {
      return;
    }
    var lines = selectedRows().map(function (row) {
      var fields = [];
      for (
        var column = range.columns[0];
        column <= range.columns[1];
        ++column
      ) {
        var cell = cellAt(column, row);
        var position = cell === null ? null : positionOf(cell);
        // a merge is copied once, at its anchor
        fields.push(
          position !== null &&
            position.column === column &&
            position.row === row
            ? clipboardText(cell)
            : "",
        );
      }
      return fields.join("\t");
    });
    event.clipboardData.setData("text/plain", lines.join("\n"));
    event.preventDefault();
  });

  var sortedColumn = -1;
  var sortedDirection = 0;

  // A plain number states no value, only its rendered text. The last
  // separator is the decimal one, which settles 1,234.56 against 1.234,56.
  function toNumber(text) {
    var cleaned = text.replace(/[^0-9,.eE+-]/g, "");
    if (cleaned.lastIndexOf(",") > cleaned.lastIndexOf(".")) {
      cleaned = cleaned.replace(/\./g, "").replace(",", ".");
    } else {
      cleaned = cleaned.replace(/,/g, "");
    }
    var value = parseFloat(cleaned);
    return isFinite(value) ? value : NaN;
  }

  // Numbers, then text, then blanks: no column is forced into one kind.
  var NUMBER = 0;
  var TEXT = 1;
  var BLANK = 2;

  function keyOf(row, index) {
    var cell = row.children[index];
    var text = cell === undefined ? "" : cell.textContent.trim();
    if (cell === undefined) {
      return { rank: BLANK, value: 0 };
    }
    // a date, a time and a formatted number state their value
    var stated = cell.getAttribute("data-odr-value");
    var value =
      stated !== null
        ? Number(stated)
        : cell.classList.contains("odr-value-type-float")
          ? toNumber(text)
          : NaN;
    return Number.isFinite(value)
      ? { rank: NUMBER, value: value }
      : { rank: text === "" ? BLANK : TEXT, value: text };
  }

  // Puts @p rows back into the chunks in their order, each chunk holding as
  // many as it did. A merged sheet has no sort, so no `rowspan` moves.
  function reorder(rows) {
    var counts = Array.prototype.map.call(chunks, function (chunk) {
      return chunk.tBodies[0].rows.length;
    });
    var at = 0;
    for (var c = 0; c < chunks.length; ++c) {
      var fragment = document.createDocumentFragment();
      for (var i = 0; i < counts[c]; ++i) {
        fragment.appendChild(rows[at++]);
      }
      chunks[c].tBodies[0].appendChild(fragment);
    }
    index = null;
    paintSelection();
  }

  function sortBy(index, direction) {
    var rows = Array.prototype.slice.call(bodyRows());
    // the labels state the file's order, whatever an edit added or took
    if (direction === 0) {
      reorder(
        rows.sort(function (a, b) {
          return rowOf(a) - rowOf(b);
        }),
      );
      return;
    }

    var keys = new Map();
    for (var i = 0; i < rows.length; ++i) {
      keys.set(rows[i], keyOf(rows[i], index));
    }

    // A blank is an absent value, not the smallest one, so it stays last either
    // way round. The stable sort keeps the document's order for ties.
    rows.sort(function (a, b) {
      var x = keys.get(a);
      var y = keys.get(b);
      if (x.rank === BLANK || y.rank === BLANK) {
        return x.rank === y.rank ? 0 : x.rank === BLANK ? 1 : -1;
      }
      if (x.rank !== y.rank) {
        return (x.rank - y.rank) * direction;
      }
      var result =
        x.rank === NUMBER
          ? x.value - y.value
          : x.value.localeCompare(y.value, undefined, { numeric: true });
      return result * direction;
    });
    reorder(rows);
  }

  // A `rowspan` would reach into a row no longer beneath it and a `colspan`
  // breaks the column index, so a merged sheet gets no sort control. Nor does
  // one whose rows load as the reader comes near: a sort needs them all.
  if (!merged && table.querySelector("[data-odr-chunk-src]") === null) {
    columnHeaders().forEach(function (header) {
      var letters = header.textContent;
      addSortControl(header);
      header.lastChild.setAttribute("title", "sort by column " + letters);
    });

    table.addEventListener(
      "click",
      function (event) {
        var control = event.target.closest(".odr-sheet-sort");
        if (control === null) {
          return;
        }
        // The header itself pins the column; only this control sorts it.
        event.stopPropagation();

        var index = control.parentElement.cellIndex;
        var direction =
          index !== sortedColumn ? 1 : sortedDirection === 1 ? -1 : 0;

        sortBy(index, direction);

        control.classList.remove("odr-sheet-sort-asc", "odr-sheet-sort-desc");
        if (direction === 1) {
          control.classList.add("odr-sheet-sort-asc");
        } else if (direction === -1) {
          control.classList.add("odr-sheet-sort-desc");
        }
        if (sortedColumn !== index && sortedColumn >= 0) {
          headerRow.children[sortedColumn]
            .querySelector(".odr-sheet-sort")
            .classList.remove("odr-sheet-sort-asc", "odr-sheet-sort-desc");
        }

        sortedColumn = direction === 0 ? -1 : index;
        sortedDirection = direction;
      },
      true,
    );
  }
  return api;
});
