// The editor of one sheet: the cell overlay, the locks, the `setCell` and
// `setCellStyle` ops. `start.js` binds one to every sheet of the page
// and keeps what they share.
(window.odr.sheetEditor || {}).bind = function (table, shared) {
  "use strict";

  var odr = window.odr;
  var parts = odr.sheetEditor;

  // of `values.js`
  var parse = parts.parse;
  var spell = parts.spell;
  var localized = parts.localized;
  var delocalized = parts.delocalized;
  var same = parts.same;
  var fromValue = parts.fromValue;
  var formulaOf = parts.formulaOf;
  var styles = parts.styles;

  // of `ranges.js`
  var STYLE_OPS = parts.STYLE_OPS;
  var STRUCTURE_OPS = parts.STRUCTURE_OPS;
  var overlaps = parts.overlaps;
  var statedName = parts.statedName;
  var bound = parts.bound;
  var arrayOf = parts.arrayOf;
  var positionsOf = parts.positionsOf;
  var spread = parts.spread;
  var readsAny = parts.readsAny;
  var movedIndex = parts.movedIndex;
  var movedSpan = parts.movedSpan;
  var NESTING = parts.NESTING;
  var inOrder = parts.inOrder;
  var cyclesOf = parts.cyclesOf;
  var difference = parts.difference;

  // of `styles.js`
  var setAttribute = parts.setAttribute;
  var TOGGLES = parts.TOGGLES;
  var KEYS = parts.KEYS;
  var styleOf = parts.styleOf;
  var internedColors = parts.internedColors;
  var statedColor = parts.statedColor;
  var snapshot = parts.snapshot;
  var restore = parts.restore;
  var paintCell = parts.paintCell;
  var valid = parts.valid;
  var runsOf = parts.runsOf;

  // this sheet's part of `spreadsheet.js`
  var sheetApi = odr.sheetFor(table);

  // where the sheet is among the sheets, which an op names
  var sheet = Number(table.getAttribute("data-odr-sheet") || 0);
  // what the rendered reads and names call it, wherever it moves
  var sheetId = sheet;
  // The extent of the whole sheet, stated only where the page renders less.
  var cut = (function () {
    var stated = table.getAttribute("data-odr-cut");
    if (stated === null) {
      return null;
    }
    var extent = stated.split(",").map(Number);
    return { columns: extent[0], rows: extent[1] };
  })();

  var outlined = null;
  var outlinedTimer = 0;

  /// The outline a refusal paints, so a host wiring nothing is not silent.
  function outline(cell) {
    if (outlined !== null) {
      outlined.classList.remove("odr-sheet-refused");
    }
    window.clearTimeout(outlinedTimer);
    outlined = cell;
    if (cell === null) {
      return;
    }
    cell.classList.add("odr-sheet-refused");
    outlinedTimer = window.setTimeout(function () {
      cell.classList.remove("odr-sheet-refused");
      outlined = null;
    }, 700);
  }

  /// The outline answers every tap; `odr.editing` drops the repeated event.
  function refuse(reason, column, row) {
    outline(sheetApi.cellAt(column, row));
    odr.editing.refuse(reason, { sheet: sheet, column: column, row: row });
  }

  /// Refuses a move to a position the sheet has and the page does not.
  function refuseCut(column, row) {
    if (
      cut !== null &&
      column >= 0 &&
      row >= 0 &&
      column < cut.columns &&
      row < cut.rows &&
      sheetApi.cellAt(column, row) === null
    ) {
      odr.editing.refuse("sheetCut", {
        sheet: sheet,
        column: column,
        row: row,
        columns: cut.columns,
        rows: cut.rows,
      });
    }
  }

  var overlay = null;
  /// The rows and columns an edit past the content made for its cell, until
  /// a write takes them into its history or the edit ends without one.
  var created = null;
  var editingAt = null;
  /// What the editor opened with, null where that was typed.
  var opened = null;
  /// The value of the open editor as `pending` last gave it out, and its text.
  var given = null;

  /// @p op, noted as partial unless its `from` is the @p whole of what it
  /// replaced.
  function noted(op, whole) {
    if (!whole) {
      shared.partial.add(op);
    }
    return op;
  }

  /// Coalesces values and style keys by position, with later writes winning.
  /// Overlapping style operations and structural edits are merge barriers.
  /// With @p all, the wire operations. Otherwise this sheet's operations
  /// and the other sheets' reference moves, tagged with their stable names.
  function coalesced(all) {
    var result = [];
    var byKey = new Map();
    for (var i = 0; i < shared.history.length; ++i) {
      var otherSheet = shared.history[i].table !== table;
      var ops = shared.history[i].ops;
      for (var j = 0; j < ops.length; ++j) {
        var op = ops[j];
        if (shared.isStrokeOp(op)) {
          // no cell reads a drawing
          if (all) {
            result.push(op);
          }
          continue;
        }
        var structure = STRUCTURE_OPS[op.op] !== undefined;
        if (!all && otherSheet && !structure) {
          continue;
        }
        if (!all && structure) {
          op = Object.assign({}, op, {
            sheetName: statedName(shared.history[i].table),
            otherSheet: otherSheet,
          });
        }
        if (structure || /Sheet$/.test(op.op)) {
          byKey.clear();
          result.push(op);
          continue;
        }
        var key = op.op + ":" + op.sheet + ":" + op.column + ":" + op.row;
        var at = byKey.get(key);
        var styles = STYLE_OPS.indexOf(op.op) !== -1;
        if (at === undefined) {
          byKey.set(key, result.length);
          result.push(op);
        } else if (styles) {
          result[at] = Object.assign({}, op, {
            from: Object.assign({}, op.from, result[at].from),
            style: Object.assign({}, result[at].style, op.style),
          });
        } else {
          // the first write's `from`, as the cell held it before the log
          var folded = Object.assign({}, op, { from: result[at].from });
          if (written.has(op)) {
            written.set(folded, written.get(op));
          }
          result[at] = folded;
        }
        if (styles) {
          byKey.forEach(function (index, other) {
            var earlier = result[index];
            if (
              other !== key &&
              STYLE_OPS.indexOf(earlier.op) !== -1 &&
              overlaps(earlier, op)
            ) {
              byKey.delete(other);
            }
          });
        }
      }
    }
    return result;
  }

  /// An undo and a redo are the same move on the page; the log tells them
  /// apart.
  function replay(move) {
    close();
    move();
    shared.repaint();
    odr.editing.changed();
    reportSelection(true);
  }

  function valueBefore(column, row) {
    return fromValue(
      sheetApi.valueAt(column, row),
      formulaOf(sheetApi.cellAt(column, row)),
    );
  }

  /// Whether the cell at a position holds @p value already.
  function holds(column, row, value) {
    var formula = formulaOf(sheetApi.cellAt(column, row)).formula;
    return value.type === "formula"
      ? formula === value.formula
      : formula === null && same(sheetApi.valueAt(column, row), value);
  }

  /// Writes @p value at a position as one step. False where that changes
  /// nothing.
  function write(column, row, value, made) {
    var step = change(column, row, value, made);
    if (step !== null) {
      recordSteps([step]);
    }
    return step !== null;
  }

  /// Joins what is already on the page to the log as one entry.
  function recordOps(ops, undo, redo) {
    shared.record({
      sheet: sheet,
      table: table,
      replay: replay,
      ops: ops,
      undo: undo,
      redo: redo,
    });
    shared.repaint();
    odr.editing.changed();
  }

  /// Joins @p steps, already on the page, to the log as one.
  function recordSteps(steps) {
    recordOps(
      steps.map(function (step) {
        return step.op;
      }),
      function () {
        sheetApi.together(function () {
          steps
            .slice()
            .reverse()
            .forEach(function (step) {
              step.undo();
            });
        });
      },
      function () {
        sheetApi.together(function () {
          steps.forEach(function (step) {
            step.redo();
          });
        });
      },
    );
  }

  /// Shows @p value at a position. The step it is, with the value it replaced
  /// in its op; null where nothing changes. A formula value states its
  /// expression in the syntax of the file, and shows nothing until it is
  /// computed. The rows and columns @p made for the cell go with its undo.
  function change(column, row, value, made) {
    var cell = sheetApi.cellAt(column, row);
    var before = sheetApi.valueAt(column, row);
    if (cell === null || before === null || holds(column, row, value)) {
      return null;
    }
    // the log replays from the formulas the file states
    readersOf();
    var formulaBefore = formulaOf(cell);
    var formula =
      value.type === "formula"
        ? {
            formula: value.formula,
            reads: formulas.module.reads(
              value.formula,
              formulas.syntax,
              sheetId,
              formulas.name,
              namesAfter(coalesced()),
            ),
          }
        : { formula: null, reads: null };
    var shownBefore = shownValue(cell, column, row);
    var shown = value.type === "formula" ? { type: "empty" } : value;
    var computedBefore = computed.get(cell);

    // what a repaint computes for the cell, and what an undo puts back
    function apply(state, show, result) {
      if (!sheetApi.showValue(column, row, show)) {
        return false;
      }
      setAttribute(cell, "data-odr-formula", state.formula);
      setAttribute(cell, "data-odr-reads", state.reads);
      if (result === undefined) {
        computed.delete(cell);
      } else {
        computed.set(cell, result);
      }
      return true;
    }

    if (!apply(formula, shown, undefined)) {
      return null;
    }
    var op = noted(
      {
        op: "setCell",
        sheet: sheet,
        column: column,
        row: row,
        from: fromValue(before, formulaBefore),
        value: value,
      },
      // `setCell` states no boolean and no error
      formulaBefore.formula !== null || shownBefore.type === before.type,
    );
    if (formula.formula !== null) {
      written.set(op, { cell: cell, reads: formula.reads });
    }
    return {
      op: op,
      undo: function () {
        apply(formulaBefore, shownBefore, computedBefore);
        if (made) {
          sheetApi.unmaterialize(made);
        }
      },
      redo: function () {
        if (made) {
          sheetApi.rematerialize(made);
        }
        apply(formula, shown, undefined);
      },
    };
  }

  /// Empties the selected cells as one step. A lock on one refuses them all.
  function clearCells() {
    var cells = sheetApi.selectedCells();
    var refused = cells.some(function (at) {
      return refuseAt(at.column, at.row);
    });
    var steps = [];
    sheetApi.together(function () {
      (refused ? [] : cells).forEach(function (at) {
        var step = change(at.column, at.row, { type: "empty" });
        if (step !== null) {
          steps.push(step);
        }
      });
    });
    if (steps.length > 0) {
      recordSteps(steps);
    }
  }

  /// What each formula cell reads, off `data-odr-reads`. Only the rectangles
  /// in this sheet, because an edit here names a position in it.
  var readers = null;

  /// The boxes of `data-odr-reads` @p stated that lie in this sheet.
  function boxesOf(stated) {
    var boxes = [];
    var groups = stated === "" ? [] : stated.split(" ");
    for (var j = 0; j < groups.length; ++j) {
      var parts = groups[j].split(",");
      if (parts.length === 5 && Number(parts[0]) === sheetId) {
        boxes.push([
          bound(parts[1]),
          bound(parts[2]),
          bound(parts[3]),
          bound(parts[4]),
        ]);
      }
    }
    return boxes;
  }

  /// Every formula, including one with no reads: ROW() and COLUMN() still
  /// change when their own cell moves.
  function readerOf(cell) {
    var at = sheetApi.positionOf(cell);
    var stated = cell.getAttribute("data-odr-reads");
    var array = arrayOf(cell);
    if (at === null || !cell.hasAttribute("data-odr-formula")) {
      return null;
    }
    return {
      cell: cell,
      formula: cell.getAttribute("data-odr-formula"),
      moves: [],
      array: array,
      at: at,
      reads: boxesOf(stated || ""),
    };
  }

  function readersOf() {
    if (readers !== null) {
      return readers;
    }
    readers = [];
    var cells = table.querySelectorAll("td[data-odr-formula]");
    for (var i = 0; i < cells.length; ++i) {
      var entry = readerOf(cells[i]);
      if (entry !== null) {
        readers.push(entry);
      }
    }
    return readers;
  }

  /// The cell a `setCell` op of a formula wrote, and what the formula reads
  /// there, so the log can replay it.
  var written = new WeakMap();

  var movedFormulas = new Map();

  /// @p formula after the row or column op @p op, null where the page cannot
  /// move it. A reference that names no sheet is on @p own, this sheet where
  /// it is left out, and on none where it is null.
  function moved(formula, op, own) {
    if (formula === null || formulas === null || formulas.module === null) {
      return null;
    }
    // spelled as `op.sheetName` is: the module folds the case of ASCII alone
    var on = own === undefined ? statedName(table) : own;
    var key = JSON.stringify([formula, on, op]);
    if (!movedFormulas.has(key)) {
      movedFormulas.set(
        key,
        formulas.module.move(formula, formulas.syntax, op.sheetName, op, on),
      );
    }
    return movedFormulas.get(key);
  }

  /// The formula of @p entry after its row and column ops, null where the
  /// page cannot move it. The ops wait in the entry until the module loads.
  function movedFormula(entry) {
    return entry.moves.reduce(function (formula, op) {
      return moved(formula, op);
    }, entry.formula);
  }

  /// The names a formula here reads, as the row and column ops of the saves
  /// and of @p ops moved them.
  function namesAfter(ops) {
    var all = formulas.savedMoves.concat(ops);
    return formulas.names.map(function (name) {
      var expression = name.expression;
      all.forEach(function (op) {
        if (STRUCTURE_OPS[op.op] !== undefined) {
          expression = moved(
            expression,
            op,
            name.sheet === null ? null : undefined,
          );
        }
      });
      return { name: name.name, sheet: name.sheet, expression: expression };
    });
  }

  /// Moves formula positions and dependencies through @p ops, marking changed
  /// inputs and omitting deleted cells.
  function walk(ops) {
    var entries = readersOf().map(function (entry) {
      return {
        cell: entry.cell,
        formula: entry.formula,
        moves: entry.moves.slice(),
        array: entry.array,
        at: { column: entry.at.column, row: entry.at.row },
        reads: entry.reads.map(function (box) {
          return box.slice();
        }),
        marked: false,
      };
    });
    ops.forEach(function (op) {
      if (op.op === "setCell") {
        entries = entries.filter(function (entry) {
          entry.marked = entry.marked || readsAny(entry, [op]);
          return entry.at.column !== op.column || entry.at.row !== op.row;
        });
        // a formula written into the cell is new, so it computes too
        var typed = written.get(op);
        if (typed !== undefined) {
          entries.push({
            cell: typed.cell,
            formula: op.value.formula,
            moves: [],
            array: null,
            at: { column: op.column, row: op.row },
            reads: boxesOf(typed.reads || ""),
            marked: true,
          });
        }
        return;
      }
      var axis = STRUCTURE_OPS[op.op];
      if (axis === undefined) {
        return;
      }
      // a box is [first column, last column, first row, last row]
      var low = axis === "row" ? 2 : 0;
      entries = entries.filter(function (entry) {
        // As in native recalculation: position-sensitive formulas can change
        // even when the values they read do not.
        entry.marked = true;
        entry.moves.push(op);
        if (op.otherSheet) {
          return true;
        }
        entry.at[axis] = movedIndex(op, entry.at[axis]);
        entry.reads = entry.reads
          .map(function (box) {
            var span = movedSpan(op, box[low], box[low + 1]);
            if (span === null) {
              return null;
            }
            var moved = box.slice();
            moved[low] = span[0];
            moved[low + 1] = span[1];
            return moved;
          })
          .filter(function (box) {
            return box !== null;
          });
        return entry.at[axis] !== null;
      });
    });
    return entries;
  }

  /// What the boolean cells of the page show, true first, empty where none
  /// does: the file spelled them in the language of whoever saved it.
  function shownBooleanWords() {
    var shown = ["", ""];
    table
      .querySelectorAll('td[data-odr-type="boolean"]')
      .forEach(function (cell) {
        var i = cell.getAttribute("data-odr-value") === "1" ? 0 : 1;
        if (shown[i] === "") {
          shown[i] = cell.textContent.trim();
        }
      });
    return shown;
  }

  /// The evaluator of `wasm/page`, where the page carries one: `<body>`
  /// states the syntax and the settings it computes with. `module` is null
  /// until it has loaded.
  var formulas = (function () {
    var syntax = document.body.getAttribute("data-odr-formula-syntax");
    if (syntax === null || !odr.editing.hasModule()) {
      return null;
    }
    var settings = {};
    var names = [];
    try {
      settings = JSON.parse(
        document.body.getAttribute("data-odr-formula-settings") || "{}",
      );
      names = JSON.parse(
        document.body.getAttribute("data-odr-formula-names") || "[]",
      );
    } catch (e) {
      return null;
    }
    return {
      syntax: syntax,
      settings: settings,
      // the names of the whole document, and the ones local to this sheet
      names: names
        .filter(function (name) {
          return name.sheet === null || name.sheet === sheetId;
        })
        .map(function (name) {
          return {
            name: name.name.toLowerCase(),
            sheet: name.sheet,
            expression: name.expression,
          };
        }),
      // the row and column ops of the saves, which wait for the module
      savedMoves: [],
      locale: document.body.getAttribute("data-odr-locale") || "",
      booleanWords: null,
      name: statedName(table).toLowerCase(),
      module: null,
      loading: null,
    };
  })();

  /// Loads the evaluator once. Resolves to whether the page computes.
  function loadFormulas() {
    if (formulas === null) {
      return Promise.resolve(false);
    }
    if (formulas.loading === null) {
      formulas.loading = shared.formulaModule().then(
        function (module) {
          formulas.module = module;
          // nothing is computed yet, so the cells show what the file wrote
          var shown = shownBooleanWords();
          formulas.booleanWords = module.booleanWords(
            formulas.locale,
            shown[0],
            shown[1],
          );
          repaintStale();
          return true;
        },
        function () {
          formulas = null;
          return false;
        },
      );
    }
    return formulas.loading;
  }

  /// What a cell holds as the evaluator reads it, from what the page shows.
  function shownValue(cell, column, row) {
    var type = cell.getAttribute("data-odr-type");
    var value = sheetApi.valueAt(column, row);
    if (type === "boolean") {
      return {
        type: "boolean",
        number: cell.getAttribute("data-odr-value") === "1" ? 1 : 0,
        text: value.text,
      };
    }
    if (type === "error") {
      return { type: "error", text: value.text };
    }
    return value;
  }

  function toFormula(value) {
    switch (value.type) {
      case "number":
      case "time":
        return { type: "number", number: value.number };
      case "date":
        return {
          type: "number",
          number: formulas.module.serial(value.number, formulas.settings),
        };
      case "boolean":
        return { type: "boolean", boolean: value.number !== 0 };
      case "error":
      case "string":
        return { type: value.type, text: value.text };
      default:
        return { type: "empty" };
    }
  }

  /// A result as `showValue` takes it, in the format the cell states.
  function toShown(cell, result) {
    if (result.type === "number") {
      var code = cell.getAttribute("data-odr-format") || "";
      var category = formulas.module.category(code);
      if (category === null) {
        return null;
      }
      var days = formulas.module.days(result.number, formulas.settings);
      var text = formulas.module.format(
        category === "date" ? formulas.module.serial(days, {}) : result.number,
        code,
        formulas.locale,
        false,
      );
      if (text === null) {
        return null;
      }
      return {
        type: category,
        number: category === "date" ? days : result.number,
        text: text,
      };
    }
    if (result.type === "boolean") {
      return {
        type: "boolean",
        number: result.boolean ? 1 : 0,
        text: formulas.booleanWords[result.boolean ? 0 : 1],
      };
    }
    if (result.type === "empty") {
      return { type: "empty" };
    }
    return { type: result.type, text: result.text };
  }

  /// Computes the marked formula cells of @p entries. Returns each marked
  /// cell's result, null where the evaluator has none: also in a cycle.
  function compute(entries, names) {
    var byCell = new Map();
    // each other cell of an array formula's range, with its place in it
    var owners = new Map();
    entries.forEach(function (entry) {
      byCell.set(entry.cell, entry);
      positionsOf(entry)
        .slice(1)
        .forEach(function (at) {
          var cell = sheetApi.cellAt(at.column, at.row);
          if (cell !== null) {
            owners.set(cell, {
              entry: entry,
              column: at.column - entry.at.column,
              row: at.row - entry.at.row,
            });
          }
        });
    });
    var results = new Map();
    var computing = new Set();
    // the cells a first pass met while they computed
    var circular = new Set();
    var depth = 0;
    var extent = null;

    // `NOW` reads the moment of the edit, in days since 1899-12-30 local time
    var moment = new Date();
    var settings = Object.assign({}, formulas.settings, {
      now:
        (moment.getTime() - moment.getTimezoneOffset() * 60000) / 86400000 +
        25569,
    });

    function evaluate(formula, column, row) {
      if (formula === null) {
        return null;
      }
      return formulas.module.evaluate(
        formula,
        formulas.syntax,
        sheetId,
        column,
        row,
        settings,
        source,
      );
    }

    // `{columns, rows, cells}` for the range an array formula fills
    function evaluateArray(formula, column, row) {
      if (formula === null) {
        return null;
      }
      return formulas.module.evaluateArray(
        formula,
        formulas.syntax,
        sheetId,
        column,
        row,
        settings,
        source,
      );
    }

    var source = {
      // a name local to the sheet before one of the whole document
      name: function (name, at) {
        var key = name.toLowerCase();
        var global = null;
        for (var i = 0; i < names.length; ++i) {
          if (names[i].name !== key) {
            continue;
          }
          if (names[i].sheet === at) {
            return names[i].expression;
          }
          if (names[i].sheet === null && global === null) {
            global = names[i].expression;
          }
        }
        return global;
      },
      sheet: function (name) {
        return name.toLowerCase() === formulas.name ? sheetId : null;
      },
      cell: function (at, column, row) {
        if (at !== sheetId) {
          return null;
        }
        var cell = sheetApi.cellAt(column, row);
        if (cell === null) {
          // the page shows all of the sheet, or not what lies past the cut
          return cut === null ? { type: "empty" } : null;
        }
        var position = sheetApi.positionOf(cell);
        if (position.column !== column || position.row !== row) {
          return { type: "empty" };
        }
        if (iterated.has(cell)) {
          return iterated.get(cell);
        }
        var entry = byCell.get(cell);
        var owner = owners.get(cell);
        if (
          owner === undefined &&
          entry !== undefined &&
          entry.array !== null
        ) {
          owner = { entry: entry, column: 0, row: 0 };
        }
        if (owner !== undefined && owner.entry.marked) {
          var array = results.has(owner.entry.cell)
            ? results.get(owner.entry.cell)
            : computeEntry(owner.entry);
          return array === null ? null : spread(array, owner.column, owner.row);
        }
        if (entry !== undefined && entry.marked) {
          return results.has(cell) ? results.get(cell) : computeEntry(entry);
        }
        var shown = shownValue(cell, column, row);
        if (cell.hasAttribute("data-odr-formula") && shown.type === "empty") {
          // a formula without a result, which the file left to a reader
          if (depth >= NESTING) {
            return null;
          }
          ++depth;
          var computed = evaluate(
            entry !== undefined
              ? entry.formula
              : cell.getAttribute("data-odr-formula"),
            column,
            row,
          );
          --depth;
          return computed;
        }
        return toFormula(shown);
      },
      extent: function () {
        if (cut !== null) {
          return { columns: cut.columns, rows: cut.rows };
        }
        if (extent === null) {
          extent = { columns: 0, rows: 0 };
          table.querySelectorAll("td").forEach(function (cell) {
            var at = sheetApi.positionOf(cell);
            if (at !== null) {
              extent.rows = Math.max(extent.rows, at.row + 1);
              extent.columns = Math.max(extent.columns, at.column + 1);
            }
          });
        }
        return extent;
      },
    };

    // a cell has no result while it computes, so a cycle has no answer
    function computeEntry(entry) {
      if (computing.has(entry.cell)) {
        circular.add(entry.cell);
        return null;
      }
      if (depth >= NESTING) {
        return null;
      }
      computing.add(entry.cell);
      ++depth;
      var result =
        entry.array !== null
          ? evaluateArray(entry.formula, entry.at.column, entry.at.row)
          : evaluate(entry.formula, entry.at.column, entry.at.row);
      --depth;
      computing.delete(entry.cell);
      results.set(entry.cell, result);
      return result;
    }

    // the cells of the cycle a step computes, and the value each holds now
    var iterated = new Map();

    // a cycle the document iterates, as a save does: in reading order, from
    // what the file holds, until no cell changes by the difference. An ods
    // write drops the result of what an edit reaches, so a save starts from 0
    function iterate(group) {
      var iteration = formulas.settings.iteration;
      group.forEach(function (entry) {
        var held =
          formulas.syntax === "opendocument"
            ? { type: "empty" }
            : toFormula(
                computed.has(entry.cell)
                  ? computed.get(entry.cell)
                  : shownValue(entry.cell, entry.at.column, entry.at.row),
              );
        iterated.set(
          entry.cell,
          held.type === "empty" ? { type: "number", number: 0 } : held,
        );
      });
      var converged = false;
      var answered = true;
      for (
        var step = 0;
        step < iteration.steps && !converged && answered;
        ++step
      ) {
        var change = 0;
        for (var i = 0; i < group.length && answered; ++i) {
          var entry = group[i];
          var value =
            entry.array === null
              ? evaluate(entry.formula, entry.at.column, entry.at.row)
              : null;
          if (value === null) {
            answered = false;
          } else {
            change = Math.max(
              change,
              difference(iterated.get(entry.cell), value),
            );
            iterated.set(entry.cell, value);
          }
        }
        converged = answered && change < iteration.difference;
      }
      // LibreOffice states `Err:523` past the steps, and Excel keeps the last
      var kept =
        converged || (answered && formulas.settings.dialect !== "libreoffice");
      group.forEach(function (entry) {
        results.set(entry.cell, kept ? iterated.get(entry.cell) : null);
        iterated.delete(entry.cell);
      });
    }

    var marked = entries.filter(function (entry) {
      return entry.marked;
    });
    function computeAll() {
      inOrder(marked).forEach(function (entry) {
        if (!results.has(entry.cell)) {
          computeEntry(entry);
        }
      });
    }
    computeAll();
    // as a save does: only a group the first pass met a cycle in iterates,
    // since a cell that reads all of its sheet reads itself only as stated
    if (formulas.settings.iteration && circular.size > 0) {
      var cycles = cyclesOf(marked).filter(function (group) {
        return group.some(function (entry) {
          return circular.has(entry.cell);
        });
      });
      results.clear();
      cycles.forEach(iterate);
      computeAll();
    }
    return results;
  }

  /// The formula cells a result went into, with what they showed before.
  var computed = new Map();

  function showResult(entry, value) {
    if (!computed.has(entry.cell)) {
      computed.set(
        entry.cell,
        shownValue(entry.cell, entry.at.column, entry.at.row),
      );
    }
    sheetApi.showValue(entry.at.column, entry.at.row, value);
  }

  /// Puts back what the cells showed, where no result stands in for it now.
  function restoreComputed(kept) {
    computed.forEach(function (before, cell) {
      if (kept.has(cell)) {
        return;
      }
      var at = sheetApi.positionOf(cell);
      // an undo may bring a deleted cell back
      if (at !== null) {
        sheetApi.showValue(at.column, at.row, before);
        computed.delete(cell);
      }
    });
  }

  var stale = [];
  var staleKey = "";

  /// The marks follow the log, not the last write, so an undo takes back what
  /// it made stale and a save clears them with the log. A formula cell
  /// reading a marked one is marked too. Where the page computes, a marked
  /// cell shows its result instead, and only one without an answer is stale.
  function repaintStale() {
    var ops = coalesced();
    var entries = walk(ops);
    var frontier = entries.filter(function (entry) {
      return entry.marked;
    });
    while (frontier.length > 0) {
      var positions = [];
      frontier.forEach(function (entry) {
        positions.push.apply(positions, positionsOf(entry));
      });
      frontier = entries.filter(function (entry) {
        return !entry.marked && readsAny(entry, positions);
      });
      frontier.forEach(function (entry) {
        entry.marked = true;
      });
    }

    for (var j = 0; j < stale.length; ++j) {
      stale[j].classList.remove("odr-sheet-stale");
    }
    stale = [];

    var marked = entries.filter(function (entry) {
      return entry.marked;
    });
    if (marked.length > 0) {
      loadFormulas();
    }
    // the page opens and computes a formula as the edits moved it
    entries.forEach(function (entry) {
      entry.formula = movedFormula(entry);
      if (
        entry.formula !== null &&
        entry.formula !== entry.cell.getAttribute("data-odr-formula")
      ) {
        entry.cell.setAttribute("data-odr-formula", entry.formula);
      }
    });
    // the `paragraph` scope leaves the results to the save
    var computes =
      formulas !== null &&
      formulas.module !== null &&
      odr.editing.scope() !== "paragraph";
    // the results go in after every cell is computed, so none reads another
    // one's new text
    var answers = new Map();
    if (computes) {
      try {
        answers = compute(entries, namesAfter(ops));
      } catch (e) {
        // a trap can leave the module's memory broken, so it computes no more
        formulas = null;
      }
    }
    var shown = new Set();
    var cells = [];
    marked.forEach(function (entry) {
      var result = answers.get(entry.cell);
      positionsOf(entry).forEach(function (at) {
        var cell = sheetApi.cellAt(at.column, at.row);
        if (cell === null) {
          return;
        }
        var element =
          result === undefined || result === null
            ? null
            : entry.array === null
              ? result
              : spread(
                  result,
                  at.column - entry.at.column,
                  at.row - entry.at.row,
                );
        var value = element === null ? null : toShown(cell, element);
        if (value !== null) {
          showResult({ cell: cell, at: at }, value);
          shown.add(cell);
          return;
        }
        cell.classList.add("odr-sheet-stale");
        stale.push(cell);
        cells.push({ column: at.column, row: at.row });
      });
    });
    restoreComputed(shown);

    // A host hears when the set moved, not on every keystroke.
    var key = cells
      .map(function (at) {
        return at.column + ":" + at.row;
      })
      .join(" ");
    if (key !== staleKey) {
      staleKey = key;
      odr.editing.stale({ sheet: sheet, cells: cells });
    }
  }

  // Offsets, not rects: blink scales a rect by the body zoom `viewport_js`
  // applies, and the overlay is laid out under that zoom.
  function place(cell) {
    // a cell in a far chunk has no geometry until the chunk is laid out
    if (odr.chunks !== undefined) {
      odr.chunks.show(cell);
    }
    var left = 0;
    var top = 0;
    for (var node = cell; node !== null; node = node.offsetParent) {
      left += node.offsetLeft;
      top += node.offsetTop;
    }
    var style = getComputedStyle(cell);
    overlay.style.left = left + "px";
    overlay.style.top = top + "px";
    overlay.style.width = cell.offsetWidth + "px";
    overlay.style.height = cell.offsetHeight + "px";
    overlay.style.textAlign = style.textAlign;
    overlay.style.color = style.color;
    overlay.style.fontFamily = style.fontFamily;
    overlay.style.fontSize = style.fontSize;
    overlay.style.fontStyle = style.fontStyle;
    overlay.style.fontWeight = style.fontWeight;
    grow();
  }

  /// A line typed past the cell's height makes the overlay taller.
  function grow() {
    var cell = sheetApi.cellAt(editingAt.column, editingAt.row);
    overlay.style.height = cell.offsetHeight + "px";
    overlay.style.height =
      Math.max(cell.offsetHeight, overlay.scrollHeight) + "px";
  }

  /// Opens the editor over a cell, holding @p typed or the cell's own string.
  /// The raise is put back down: the overlay shows what it would have.
  function edit(column, row, typed) {
    finish();
    if (!odr.editing.isEnabled() || refuseAt(column, row)) {
      return false;
    }
    var cell = sheetApi.cellAt(column, row);
    if (cell === null) {
      // an empty cell of the grid past the content gets its rows and columns
      // made first (`spreadsheet-editing.md` decision 14)
      if (!sheetApi.inGrid(column, row)) {
        return false;
      }
      var made = sheetApi.materialize(column, row);
      if (made === null) {
        refuse("unsupportedEdit", column, row);
        return false;
      }
      created = made;
      cell = sheetApi.cellAt(column, row);
    }
    sheetApi.pin({ column: column, row: row });
    sheetApi.lower();

    // typed input replaces the formula, so only an opened one needs the module
    var stated = typed === null ? cell.getAttribute("data-odr-formula") : null;
    var input =
      stated !== null && formulas !== null && formulas.module !== null
        ? formulas.module.toInput(stated, formulas.syntax, formulas.locale)
        : null;
    if (stated !== null && input === null) {
      refuse("formulaInput", column, row);
      return false;
    }
    var value = sheetApi.valueAt(column, row);
    editingAt = { column: column, row: row };
    overlay = document.createElement("textarea");
    overlay.className = "odr-sheet-editor";
    overlay.value =
      typed !== null
        ? typed
        : stated !== null
          ? "=" + localized(input)
          : spell(value);
    opened = typed === null ? overlay.value : null;
    // in the page first, so `place` can measure the lines it holds
    document.body.appendChild(overlay);
    place(cell);
    overlay.addEventListener("keydown", overlayKey);
    overlay.addEventListener("input", grow);
    overlay.addEventListener("blur", finish);
    overlay.focus();
    odr.editing.selectionMoved();
    if (typed === null) {
      overlay.select();
    }
    return true;
  }

  function close() {
    var input = overlay;
    given = null;
    overlay = null;
    editingAt = null;
    odr.editing.selectionMoved();
    if (input !== null) {
      input.remove();
    }
    if (created !== null) {
      sheetApi.unmaterialize(created);
      created = null;
    }
  }

  function untouched() {
    return overlay.value === opened;
  }

  /// Where @p ops move the position @p at of a cell that is made for the
  /// editor alone. Null where it goes, or where the ops are not known.
  function movedBy(ops, at) {
    if (ops === null) {
      return null;
    }
    var to = { column: at.column, row: at.row };
    ops.forEach(function (op) {
      var axis = STRUCTURE_OPS[op.op];
      if (axis !== undefined && op.sheet === sheet && to[axis] !== null) {
        to[axis] = movedIndex(op, to[axis]);
      }
    });
    return to.column === null || to.row === null ? null : to;
  }

  /// Takes an open editor away while another participant's edit @p moves the
  /// cells, or while its own cell is made for it alone. The function it
  /// answers opens it again where the ops moved it to.
  function suspend(moves) {
    if (overlay === null || (!moves && created === null)) {
      return function () {};
    }
    var at = editingAt;
    var cell = created === null ? sheetApi.cellAt(at.column, at.row) : null;
    var typed = untouched() ? null : overlay.value;
    var from = overlay.selectionStart;
    var end = overlay.selectionEnd;
    close();
    return function (ops) {
      var to = cell === null ? movedBy(ops, at) : sheetApi.positionOf(cell);
      if (
        to !== null &&
        table.isConnected &&
        edit(to.column, to.row, typed) &&
        typed !== null
      ) {
        overlay.setSelectionRange(from, end);
      }
    };
  }

  /// Ends an open edit: what it holds is committed, and a refused formula is
  /// dropped rather than left in an overlay nothing focuses again.
  function finish() {
    if (!commit(0, 0)) {
      close();
    }
  }

  /// The value the editor holds. Null for a formula the page cannot take,
  /// which @p refused tells of: past the scope, without the evaluator, and
  /// where it does not parse.
  function typedValue(refused) {
    var text = overlay.value;
    var at = editingAt;
    if (text.charAt(0) !== "=") {
      return parse(text);
    }
    if (odr.editing.scope() === "paragraph") {
      refused("outOfScope", at.column, at.row);
      return null;
    }
    if (formulas === null || formulas.module === null) {
      refused("formulaInput", at.column, at.row);
      return null;
    }
    var expression = formulas.module.toFile(
      delocalized(text.slice(1)),
      formulas.syntax,
      formulas.locale,
    );
    if (expression === null) {
      refused("formulaInvalid", at.column, at.row);
      return null;
    }
    return { type: "formula", formula: expression };
  }

  /// The op that would commit the open editor, for a save that does not wait
  /// for it. The page stays as it is, so Escape still drops what is typed.
  function pending() {
    given = null;
    // a save tells of nothing, since the text may not be finished
    var value =
      overlay === null || untouched() ? null : typedValue(function () {});
    if (value === null || holds(editingAt.column, editingAt.row, value)) {
      return [];
    }
    given = { text: overlay.value, value: value };
    return [
      {
        op: "setCell",
        sheet: sheet,
        column: editingAt.column,
        row: editingAt.row,
        from: valueBefore(editingAt.column, editingAt.row),
        value: value,
      },
    ];
  }

  /// Writes what a save took from the open editor, which stays open.
  function takeGiven() {
    if (given === null) {
      return;
    }
    var taken = given;
    given = null;
    opened = taken.text;
    if (write(editingAt.column, editingAt.row, taken.value, created)) {
      created = null;
    }
  }

  /// Commits what is typed and moves the pin by (@p columns, @p rows). A
  /// refused formula leaves the editor open.
  function commit(columns, rows) {
    if (overlay === null) {
      return false;
    }
    var at = editingAt;
    var typed = !untouched();
    var value = typed ? typedValue(refuse) : null;
    if (typed && value === null) {
      return false;
    }
    var made = created;
    created = null;
    close();
    if (!(typed && write(at.column, at.row, value, made)) && made !== null) {
      sheetApi.unmaterialize(made);
    }
    sheetApi.pin(at);
    if (columns !== 0 || rows !== 0) {
      var next = {
        column: at.column + columns,
        row: rows === 0 ? at.row : sheetApi.rowBeside(at.row, rows),
      };
      if (!sheetApi.goToCell(next.column, next.row)) {
        refuseCut(next.column, next.row);
      }
    }
    return true;
  }

  /// The open editor's own keys, which no config takes away: they are the way
  /// out of the overlay.
  function overlayKey(event) {
    // Typing is the overlay's, not the sheet's underneath it.
    event.stopPropagation();
    // the key is the input method's; WebKit tells by the code alone
    if (event.isComposing || event.keyCode === 229) {
      return;
    }
    if (event.key === "Escape") {
      close();
    } else if (
      event.key === "Enter" &&
      (event.altKey || event.ctrlKey || event.metaKey)
    ) {
      // a line break, as Alt+Enter in Excel and Ctrl+Enter in Calc
      overlay.setRangeText(
        "\n",
        overlay.selectionStart,
        overlay.selectionEnd,
        "end",
      );
      grow();
    } else if (event.key === "Enter") {
      commit(0, event.shiftKey ? -1 : 1);
    } else if (event.key === "Tab") {
      commit(event.shiftKey ? -1 : 1, 0);
    } else {
      return;
    }
    event.preventDefault();
  }

  /// Whether a key at @p target types into a field the page or the host owns.
  function typingIn(target) {
    return (
      target !== null &&
      (target.isContentEditable ||
        /^(INPUT|TEXTAREA|SELECT)$/.test(target.tagName))
    );
  }

  /// What a pinned cell does with a key when no editor is open. Captured, so
  /// these never reach the pin and the sort beneath. The chord is `editing.js`'s.
  function pinnedKey(event) {
    if (
      !odr.editing.isEnabled() ||
      overlay !== null ||
      event.ctrlKey ||
      event.metaKey ||
      event.altKey ||
      typingIn(event.target)
    ) {
      return;
    }

    var at = sheetApi.pinned();
    var clears = event.key === "Delete" || event.key === "Backspace";
    if (at === null) {
      return;
    }
    // a pinned header names no one cell
    if (
      (at.column === null || at.row === null) &&
      (!clears || odr.editing.scope() === "paragraph")
    ) {
      return;
    }

    if (event.key === "Enter" || event.key === "F2") {
      edit(at.column, at.row, null);
    } else if (clears) {
      if (odr.editing.scope() === "paragraph") {
        if (!refuseAt(at.column, at.row)) {
          write(at.column, at.row, { type: "empty" });
        }
      } else {
        clearCells();
      }
    } else if (event.key.length === 1) {
      edit(at.column, at.row, event.key);
    } else {
      return;
    }
    event.stopPropagation();
    event.preventDefault();
  }

  if (odr.takesKeys("navigation")) {
    document.addEventListener("keydown", pinnedKey, true);
  }

  // `spreadsheet.js` moves the pin; a move past the cut is refused here
  table.addEventListener("odr-sheet-move-refused", function (event) {
    if (odr.editing.isEnabled()) {
      refuseCut(event.detail.column, event.detail.row);
    }
  });

  window.addEventListener("resize", function () {
    if (overlay !== null) {
      place(sheetApi.cellAt(editingAt.column, editingAt.row));
    }
  });

  /// The cell under a click: a `td`, or in the grid past the content the
  /// empty cell the grid pinned for that click.
  function targetPosition(event) {
    var at = sheetApi.positionOf(event.target.closest("td"));
    if (
      at === null &&
      event.target.closest(".odr-sheet-grid-below,.odr-sheet-grid-right") !==
        null
    ) {
      var pin = sheetApi.pinned();
      if (pin !== null && pin.cell === null) {
        at = { column: pin.column, row: pin.row };
      }
    }
    return at;
  }

  table.addEventListener("dblclick", function (event) {
    var at = odr.editing.isEnabled() ? targetPosition(event) : null;
    if (at !== null) {
      edit(at.column, at.row, null);
    }
  });

  /// Gesture policy, the viewer's to set. `editOnClick` unstated asks the
  /// pointer. `HtmlConfig::sheet_edit_on_click` states the start value.
  var onClick = document.body.getAttribute("data-odr-sheet-edit-on-click");
  var options = {
    editOnClick: onClick === null ? null : onClick === "true",
    // the empty grid past the content, which `spreadsheet.js` draws
    grid: sheetApi.hasGrid(),
  };

  /// Whether a click opens the editor, where a double click always does. The
  /// pointer answers only while `editOnClick` is unstated, because it is a
  /// guess: an android WebView reports a fine one on a touch screen.
  function tapEdits() {
    // `!= null` so an unset key a host passes reads as unstated, not as off
    if (options.editOnClick != null) {
      return !!options.editOnClick;
    }
    return (
      typeof window.matchMedia === "function" &&
      window.matchMedia("(pointer: coarse)").matches
    );
  }

  /// Merged into what is set; an unknown key throws.
  function setSheetOptions(value) {
    Object.keys(value || {}).forEach(function (key) {
      if (!Object.prototype.hasOwnProperty.call(options, key)) {
        throw new Error("odr.editing: unknown sheet option " + key);
      }
      options[key] = value[key];
    });
    options.grid = sheetApi.setGrid(options.grid);
  }

  function getSheetOptions() {
    var copy = {};
    Object.keys(options).forEach(function (key) {
      copy[key] = options[key];
    });
    // `odr.sheet.setGrid` turns it too
    copy.grid = sheetApi.hasGrid();
    return copy;
  }

  // A locked cell says so on the click, not on the double click. A shift
  // click spans a selection and opens nothing.
  table.addEventListener("click", function (event) {
    var at =
      odr.editing.isEnabled() && overlay === null && !event.shiftKey
        ? targetPosition(event)
        : null;
    if (at === null) {
      return;
    }
    if (lockAt(at.column, at.row) !== null) {
      refuseAt(at.column, at.row);
      return;
    }
    if (tapEdits()) {
      edit(at.column, at.row, null);
    }
  });

  /// The lock on the cell at (@p column, @p row), or null where it has none.
  function lockAt(column, row) {
    var cell = sheetApi.cellAt(column, row);
    if (cell === null) {
      return null;
    }
    var lock = cell.getAttribute("data-odr-lock");
    // as `cell_lock` writes it for a page without the module
    if (
      lock === null &&
      formulas === null &&
      cell.hasAttribute("data-odr-formula")
    ) {
      return "formula";
    }
    return lock;
  }

  /// Whether the cell at (@p column, @p row) refuses a write, which is also
  /// what tells the host.
  function refuseAt(column, row) {
    if (!odr.editing.isEditable()) {
      refuse("readOnly", column, row);
      return true;
    }
    var lock = lockAt(column, row);
    if (lock !== null) {
      refuse(lock, column, row);
      return true;
    }
    return false;
  }

  /// Opens the editor over a cell, as a double click does.
  function editAt(column, row) {
    return edit(column, row, null);
  }

  /// What the selected cells agree on: a key per property with one value
  /// across them, and none where they differ.
  function summary() {
    var result = {};
    var cells = sheetApi.selectedCells();
    if (cells.length === 0) {
      return result;
    }
    var styles = cells.map(function (at) {
      return styleOf(at.cell);
    });
    KEYS.forEach(function (key) {
      for (var i = 1; i < styles.length; ++i) {
        if (styles[i][key] !== styles[0][key]) {
          return;
        }
      }
      result[key] = styles[0][key];
    });
    return result;
  }

  var lastReported = null;

  function reportSelection(force) {
    if (!odr.editing.isEnabled()) {
      return;
    }
    var shown = summary();
    var key = JSON.stringify(shown);
    if (key === lastReported && force !== true) {
      return;
    }
    lastReported = key;
    odr.editing.selectionChanged(shown);
  }

  table.addEventListener("odr-sheet-select", function () {
    reportSelection(false);
    odr.editing.selectionMoved();
  });

  /// The pin and the focus as `collaborative-editing.md` presence item 2
  /// addresses them; a header's row or column spans what the page renders.
  /// Null where nothing is pinned.
  function presence() {
    var range = sheetApi.selection();
    if (range === null) {
      return null;
    }
    var pin = sheetApi.pinned();
    // the first and the last row shown may be neighbours under a sort
    var rows =
      range.focus === null
        ? sheetApi.selectedRows().sort(function (a, b) {
            return a - b;
          })
        : [];
    var anchor =
      range.focus === null
        ? { column: range.columns[0], row: rows[0] }
        : { column: pin.column, row: pin.row };
    var focus =
      range.focus === null
        ? { column: range.columns[1], row: rows[rows.length - 1] }
        : range.focus;
    return {
      sheet: sheet,
      ranges: [{ anchor: anchor, focus: focus }],
      editing: editingAt !== null,
    };
  }

  /// Where @p selection shows: its focus cell outlined, dashed until its
  /// owner has the editor open, and a range wider than that cell tinted.
  function resolveSelection(selection) {
    var boxes = [];
    selection.ranges.forEach(function (range) {
      var focus = range.focus;
      boxes.push({
        rect: function () {
          return sheetApi.rectOf(
            [focus.column, focus.column],
            [focus.row, focus.row],
          );
        },
        dashed: !selection.editing,
      });
      var columns = [range.anchor.column, focus.column].sort(function (a, b) {
        return a - b;
      });
      var rows = [range.anchor.row, focus.row].sort(function (a, b) {
        return a - b;
      });
      if (columns[0] !== columns[1] || rows[0] !== rows[1]) {
        boxes.push({
          rect: function () {
            return sheetApi.rectOf(columns, rows);
          },
          fill: true,
        });
      }
    });
    var last = selection.ranges[selection.ranges.length - 1];
    var target =
      last === undefined
        ? null
        : sheetApi.cellAt(last.focus.column, last.focus.row);
    // a row in a chunk the page has not filled yet; it fills them downwards
    var unfilled =
      last !== undefined &&
      target === null &&
      sheetApi.rectOf(
        [last.focus.column, last.focus.column],
        [last.focus.row, last.focus.row],
      ) === null;
    return {
      ranges: [],
      caret: null,
      boxes: boxes,
      target: target || table,
      away:
        unfilled && table.getBoundingClientRect().height > 0
          ? "bottom"
          : undefined,
    };
  }

  /// A style op on a cell, or on a row or a column where @p column or @p row
  /// is null. @p shown is the style the cell, or the first cell of the row or
  /// column, had before; the op's `from` takes @p style's keys from it.
  function styleOp(kind, column, row, style, shown) {
    var op = { op: kind, sheet: sheet };
    if (column !== null) {
      op.column = column;
    }
    if (row !== null) {
      op.row = row;
    }
    op.from = {};
    Object.keys(style).forEach(function (key) {
      op.from[key] = shown[key];
    });
    // the wire has no unsized cell
    if (op.from.size === null) {
      op.from.size = "11pt";
    }
    op.style = Object.assign({}, style);
    return op;
  }

  /// Formats the selection; on an empty cell of the grid past the content,
  /// its rows and columns are made first, and the step owns them as an
  /// edit's does (`spreadsheet-editing.md` decision 14). A style
  /// `formatCells` refuses takes them away again.
  function format(style) {
    var pin = sheetApi.pinned();
    var made = null;
    if (
      pin !== null &&
      pin.cell === null &&
      pin.column !== null &&
      pin.row !== null &&
      odr.editing.isEnabled() &&
      odr.editing.isEditable()
    ) {
      made = sheetApi.materialize(pin.column, pin.row);
      if (made === null) {
        refuse("unsupportedEdit", pin.column, pin.row);
        return false;
      }
      sheetApi.pin({ column: pin.column, row: pin.row });
    }
    var steps = shared.history.length;
    var done = formatCells(style);
    if (made !== null) {
      if (done && shared.history.length > steps) {
        var entry = shared.history[shared.history.length - 1];
        var undo = entry.undo;
        var redo = entry.redo;
        entry.undo = function () {
          undo();
          sheetApi.unmaterialize(made);
        };
        entry.redo = function () {
          sheetApi.rematerialize(made);
          redo();
        };
      } else {
        sheetApi.unmaterialize(made);
      }
    }
    return done;
  }

  /// States @p style on every selected cell as one undo step. A lock refuses
  /// a value, not a style.
  function formatCells(style) {
    finish();
    if (!odr.editing.isEnabled()) {
      return false;
    }
    if (!odr.editing.isEditable()) {
      odr.editing.refuse("readOnly", { sheet: sheet });
      return false;
    }
    if (!styles) {
      odr.editing.refuse("unsupportedEdit", { sheet: sheet });
      return false;
    }
    var cells = sheetApi.selectedCells();
    if (
      cells.length === 0 ||
      Object.keys(style).length === 0 ||
      !valid(style)
    ) {
      odr.editing.refuse("unsupportedEdit", { sheet: sheet });
      return false;
    }
    var ops = [];
    var interned = style.color === undefined ? null : internedColors();
    var before = function (cell) {
      var shown = styleOf(cell);
      if (interned !== null) {
        shown.color = statedColor(cell, interned);
      }
      return shown;
    };
    // a header stands for its whole row or column, past the rendered extent
    var pin = sheetApi.pinned();
    var header = pin.row === null || pin.column === null;
    if (header) {
      var op = styleOp(
        pin.row === null ? "setColumnStyle" : "setRowStyle",
        pin.column,
        pin.row,
        style,
        before(cells[0].cell),
      );
      // `from` is one style for all of the cells
      var uniform = cells.every(function (at) {
        var held = before(at.cell);
        return Object.keys(op.from).every(function (key) {
          return held[key] === op.from[key];
        });
      });
      ops.push(noted(op, uniform));
    } else {
      cells.forEach(function (at) {
        ops.push(
          styleOp("setCellStyle", at.column, at.row, style, before(at.cell)),
        );
      });
    }
    paintCells(cells, style, ops);
    reportSelection(true);
    return true;
  }

  /// Paints @p style on @p cells as one step of @p ops.
  function paintCells(cells, style, ops) {
    var befores = [];
    var afters = [];
    var rows = new Set();
    cells.forEach(function (at) {
      befores.push(snapshot(at.cell));
      paintCell(at.cell, style);
      afters.push(snapshot(at.cell));
      rows.add(at.row);
    });
    var reflow = function () {
      sheetApi.reflowRows(Array.from(rows));
    };
    shared.record({
      sheet: sheet,
      table: table,
      replay: replay,
      ops: ops,
      undo: function () {
        befores.forEach(restore);
        reflow();
      },
      redo: function () {
        afters.forEach(restore);
        reflow();
      },
    });
    reflow();
    odr.editing.changed();
  }

  /// A mixed selection turns on, as Word does.
  function toggle(property) {
    if (TOGGLES.indexOf(property) === -1) {
      odr.editing.refuse("unsupportedEdit", { sheet: sheet });
      return false;
    }
    var style = {};
    style[property] = summary()[property] !== true;
    return format(style);
  }

  /// Whether @p count rows or columns at @p index cut through the range of an
  /// array formula, which the library refuses as it refuses a cut merge.
  function cutsArray(axis, index, count, insert) {
    return walk(coalesced()).some(function (entry) {
      if (entry.array === null) {
        return false;
      }
      var first = entry.at[axis];
      var last =
        first + (axis === "row" ? entry.array.rows : entry.array.columns) - 1;
      if (insert) {
        return first < index && index <= last;
      }
      var end = index + count - 1;
      return !(end < first || index > last || (index <= first && end >= last));
    });
  }

  /// Edits the selected rows or columns as one undo step; @p after inserts
  /// after the selection. Captures formulas before the first structural edit.
  function editStructure(axis, insert, after) {
    finish();
    if (!odr.editing.isEnabled()) {
      return false;
    }
    if (!odr.editing.isEditable()) {
      odr.editing.refuse("readOnly", { sheet: sheet });
      return false;
    }
    readersOf();
    var range = sheetApi.selection();
    var span =
      range === null ? null : axis === "row" ? range.rows : range.columns;
    var index = span === null ? null : after ? span[1] + 1 : span[0];
    var rows = axis === "row" ? sheetApi.selectedRows() : [];
    var count =
      span === null
        ? 0
        : axis === "row"
          ? rows.length
          : insert
            ? span[1] - span[0] + 1
            : Math.min(span[1] + 1, sheetApi.extent().columns) - span[0];
    // the grid past the content is empty: nothing moves, nothing to record
    if (
      index !== null &&
      (axis === "row" ? sheetApi.inGrid(0, index) : sheetApi.inGrid(index, 0))
    ) {
      return true;
    }
    var runs =
      insert || axis === "column" || index === null
        ? [{ index: index, count: count }]
        : runsOf(
            rows.filter(function (row) {
              return !sheetApi.inGrid(0, row);
            }),
          );
    var cuts = runs.some(function (run) {
      return (
        run.index !== null && cutsArray(axis, run.index, run.count, insert)
      );
    });
    if (count < 1 || cuts || !moveLines(axis, insert, runs, after)) {
      var detail = { sheet: sheet };
      detail[axis] = index;
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    reportSelection(true);
    return true;
  }

  /// Inserts or deletes the rows or columns of @p runs as one step.
  function moveLines(axis, insert, runs, after) {
    shared.captureFormulas();
    var index = runs[0].index;
    var count = runs[0].count;
    var taken;
    if (axis === "column") {
      taken = insert
        ? sheetApi.insertColumns(index, count)
        : sheetApi.deleteColumns(index, count);
    } else if (insert) {
      taken = sheetApi.insertRows(index, count, after);
      taken = taken === null ? null : [{ index: index, rows: taken }];
    } else {
      taken = sheetApi.deleteRuns(runs);
    }
    if (taken === null) {
      return false;
    }
    var takeOut = function () {
      if (axis === "column") {
        sheetApi.deleteColumns(index, count);
      } else {
        sheetApi.deleteRuns(runs);
      }
    };
    var putBack = function () {
      if (axis === "column") {
        sheetApi.restoreColumns(index, taken);
      } else {
        sheetApi.restoreRuns(taken, after);
      }
    };
    recordOps(
      runs.map(function (run) {
        var op = {
          op:
            (insert ? "insert" : "delete") +
            (axis === "row" ? "Rows" : "Columns"),
          sheet: sheet,
        };
        op[axis] = run.index;
        op.count = run.count;
        return op;
      }),
      insert ? takeOut : putBack,
      insert ? putBack : takeOut,
    );
    return true;
  }

  /// The cells @p op names: one, or each of a row or column the page shows.
  /// A cell of the grid past the content is made, and the step owns it.
  function cellsOf(op) {
    if (op.op === "setCellStyle") {
      var cell = sheetApi.cellAt(op.column, op.row);
      return cell === null
        ? []
        : [{ cell: cell, column: op.column, row: op.row }];
    }
    var extent = sheetApi.extent();
    var result = [];
    var seen = new Set();
    var length = op.op === "setRowStyle" ? extent.columns : extent.rows;
    for (var i = 0; i < length; ++i) {
      var column = op.op === "setRowStyle" ? i : op.column;
      var row = op.op === "setRowStyle" ? op.row : i;
      var at = sheetApi.cellAt(column, row);
      if (at !== null && !seen.has(at)) {
        seen.add(at);
        result.push({ cell: at, column: column, row: row });
      }
    }
    return result;
  }

  /// Applies another participant's @p op to this sheet; false where it cannot.
  function applyOp(op) {
    var axis = STRUCTURE_OPS[op.op];
    if (axis !== undefined) {
      readersOf();
      // the grid past the content is empty: nothing moves
      var index = op[axis];
      if (
        axis === "row" ? sheetApi.inGrid(0, index) : sheetApi.inGrid(index, 0)
      ) {
        return true;
      }
      return moveLines(axis, op.op.indexOf("insert") === 0, [
        { index: index, count: op.count },
      ]);
    }
    if (op.op === "setCell") {
      if (
        op.value.type === "formula" &&
        (formulas === null || formulas.module === null)
      ) {
        return false;
      }
    } else if (STYLE_OPS.indexOf(op.op) === -1 || !styles || !valid(op.style)) {
      return false;
    }
    var made = null;
    if (
      (op.op === "setCell" || op.op === "setCellStyle") &&
      sheetApi.cellAt(op.column, op.row) === null
    ) {
      made = sheetApi.materialize(op.column, op.row);
      if (made === null) {
        return false;
      }
    }
    if (op.op === "setCell") {
      if (write(op.column, op.row, op.value, made)) {
        return true;
      }
      // nothing written is right only where the cell holds the value already
      var held =
        sheetApi.cellAt(op.column, op.row) !== null &&
        holds(op.column, op.row, op.value);
      if (made !== null) {
        sheetApi.unmaterialize(made);
      }
      return held;
    }
    paintCells(cellsOf(op), op.style, [op]);
    if (made !== null) {
      var entry = shared.history[shared.history.length - 1];
      var undo = entry.undo;
      entry.undo = function () {
        undo();
        sheetApi.unmaterialize(made);
      };
    }
    return true;
  }

  /// Inserts as many rows as the selection spans, `above` it or `below` it.
  function insertRows(where) {
    if (where !== undefined && where !== "above" && where !== "below") {
      odr.editing.refuse("unsupportedEdit", { sheet: sheet });
      return false;
    }
    return editStructure("row", true, where === "below");
  }

  /// Inserts as many columns as the selection spans, `left` of it or `right`
  /// of it.
  function insertColumns(where) {
    if (where !== undefined && where !== "left" && where !== "right") {
      odr.editing.refuse("unsupportedEdit", { sheet: sheet });
      return false;
    }
    return editStructure("column", true, where === "right");
  }

  var chords = { b: "bold", i: "italic", u: "underline" };

  /// The formatting chords, where the config gives the scripts the shortcuts.
  function chordKey(event) {
    if (
      !odr.editing.isEnabled() ||
      overlay !== null ||
      event.altKey ||
      !(event.ctrlKey || event.metaKey) ||
      typingIn(event.target)
    ) {
      return;
    }
    // a header selected: Shift with `+` inserts before it, `-` deletes, as in
    // Excel
    var pin = sheetApi.pinned();
    var axis =
      pin === null || (pin.column === null) === (pin.row === null)
        ? null
        : pin.column === null
          ? "row"
          : "column";
    if (
      axis !== null &&
      (event.key === "+" || (event.shiftKey && event.key === "="))
    ) {
      editStructure(axis, true, false);
    } else if (axis !== null && event.key === "-" && !event.shiftKey) {
      editStructure(axis, false, false);
    } else {
      var property = chords[event.key.toLowerCase()];
      // an empty cell of the grid has no `td` yet, and `format` makes one
      var empty = pin !== null && pin.cell === null && pin.row !== null;
      if (
        property === undefined ||
        (sheetApi.selectedCells().length === 0 && !empty)
      ) {
        return;
      }
      toggle(property);
    }
    event.stopPropagation();
    event.preventDefault();
  }

  if (odr.takesKeys("shortcuts")) {
    document.addEventListener("keydown", chordKey, true);
  }

  return {
    sheet: sheetApi,
    index: function () {
      return sheet;
    },
    place: function (index) {
      sheet = index;
    },
    finish: finish,
    pending: pending,
    takeGiven: takeGiven,
    suspend: suspend,
    apply: applyOp,
    presence: presence,
    resolveSelection: resolveSelection,
    close: close,
    coalesced: coalesced,
    captureFormulas: readersOf,
    loadFormulas: loadFormulas,
    setOptions: setSheetOptions,
    getOptions: getSheetOptions,
    lockAt: lockAt,
    refuseAt: refuseAt,
    editAt: editAt,
    format: format,
    toggle: toggle,
    insertRows: insertRows,
    deleteRows: function () {
      return editStructure("row", false, false);
    },
    insertColumns: insertColumns,
    deleteColumns: function () {
      return editStructure("column", false, false);
    },
    enable: function () {
      loadFormulas();
      reportSelection(true);
      if (cut !== null) {
        odr.editing.refuse("sheetCut", {
          sheet: sheet,
          columns: cut.columns,
          rows: cut.rows,
        });
      }
    },
    committed: function () {
      // what the formula cells and the names read, where the saved rows put it
      readers = walk(coalesced());
      if (formulas !== null) {
        formulas.savedMoves = formulas.savedMoves.concat(
          coalesced().filter(function (op) {
            return STRUCTURE_OPS[op.op] !== undefined;
          }),
        );
      }
      // the results shown are the ones the save wrote
      computed.clear();
    },
    repaint: repaintStale,
  };
};
