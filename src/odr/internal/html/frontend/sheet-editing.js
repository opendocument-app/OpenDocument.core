// The sheet's editor, attached to `odr.editing`: the cell overlay, the locks,
// the `setCell` and `setCellStyle` ops. The mode itself is `editing.js`.
// Every sheet of the page gets the editor below to itself. One history holds
// the steps of all of them in the order taken, because an op on one sheet can
// move what a formula on another names (`spreadsheet-editing.md`).
(function (bindEditor) {
  "use strict";

  var tables = document.querySelectorAll(".odr-sheet");
  if (tables.length === 0) {
    return;
  }
  var odr = (window.odr = window.odr || {});

  var shared = {
    history: [],
    undone: [],
    // the steps before it hold another participant's edits, which undo does
    // not reach
    floor: 0,
    sent: odr.editing.sentLog(invertOp, applyRemote),
    connected: false,
    // while the page applies another participant's ops: what the editors
    // record then is not sent
    remote: false,
    // the ops whose `from` leaves out some of what they replaced
    partial: new WeakSet(),
    // a drawn line is `<client>:<n>`, as an element `document.js` creates
    client: Math.floor(Math.random() * 0x7fffffff),
    lastMinted: 0,
    // where each erased line sat, by its id, for a restore another
    // participant sends
    erased: new Map(),
    isStrokeOp: function (op) {
      return /^insertStroke$|Element$/.test(op.op);
    },
    // one evaluator for every sheet of the page, and for the stream
    formulaModule: function () {
      return odr.editing.module();
    },
    /// Puts @p entry on the history; a connected page sends its ops.
    record: function (entry) {
      shared.history.push(entry);
      shared.undone = [];
      if (!shared.remote) {
        shared.sent.remember(odr.editing.submit(entry.ops), entry.ops, function () {
          entry.undo();
          shared.history.splice(shared.history.lastIndexOf(entry), 1);
        });
      }
    },
  };
  var editors = Array.prototype.map.call(tables, function (table) {
    return bindEditor(table, shared);
  });
  var editorOfTable = new WeakMap();
  editors.forEach(function (editor) {
    editorOfTable.set(editor.sheet.table, editor);
  });

  var template = document.querySelector("template.odr-sheet-template");
  /// What a host set on every sheet, for one that comes later.
  var sheetOptions = {};
  /// The next `data-odr-sheet`, which a sheet keeps wherever it moves.
  var nextId = tables.length;

  /// Takes the sheets as the page holds them now: an op names a sheet by its
  /// position at that time.
  function followSheets() {
    odr.followSheets();
    editors = odr.sheets.map(function (api, index) {
      var editor = editorOfTable.get(api.table);
      if (editor === undefined) {
        editor = bindEditor(api.table, shared);
        editorOfTable.set(api.table, editor);
        editor.setOptions(sheetOptions);
        if (odr.editing.isEnabled()) {
          editor.enable();
        }
      }
      editor.place(index);
      return editor;
    });
  }

  function takeSheet(table) {
    odr.sheetFor(table).pin(null);
    table.remove();
    followSheets();
  }

  /// Puts @p table at @p index among the other sheets.
  function placeSheet(table, index) {
    var others = editors
      .map(function (editor) {
        return editor.sheet.table;
      })
      .filter(function (other) {
        return other !== table;
      });
    var last = others[others.length - 1];
    last.parentNode.insertBefore(
      table,
      index < others.length ? others[index] : last.nextSibling
    );
    followSheets();
  }

  /// Runs @p apply as the step that @p op is.
  function sheetStep(op, apply, revert) {
    apply();
    shared.record({
      sheet: op.sheet === undefined ? op.index : op.sheet,
      table: null,
      replay: function (move) {
        editors.forEach(function (editor) {
          editor.close();
        });
        move();
        odr.editing.changed();
      },
      ops: [op],
      undo: revert,
      redo: apply,
    });
    odr.editing.changed();
  }

  function isIndex(value, end) {
    return Number.isInteger(value) && value >= 0 && value < end;
  }

  /// @p name where a new sheet can take it, as `Spreadsheet::insert_sheet`
  /// decides it; a free one where it is empty, else null.
  function sheetName(name) {
    var taken = odr.editing.sheetNames().map(function (other) {
      return other.toLowerCase();
    });
    if (name === undefined || name === "") {
      var number = taken.length + 1;
      while (taken.indexOf("sheet" + number) !== -1) {
        number += 1;
      }
      return "Sheet" + number;
    }
    return typeof name === "string" &&
      !/[[\]*?:/\\]|^'|'$/.test(name) &&
      Array.from(name).length <= 31 &&
      taken.indexOf(name.toLowerCase()) === -1
      ? name
      : null;
  }

  /// Runs a sheet op; null where the page or the workbook cannot take it, else
  /// the sheet it was about.
  function runSheetOp(op) {
    if (template === null) {
      return null;
    }
    var table;
    if (op.op === "insertSheet") {
      var name = sheetName(op.name);
      if (name === null || !isIndex(op.index, editors.length + 1)) {
        return null;
      }
      table = document
        .importNode(template.content, true)
        .querySelector(".odr-sheet");
      table.setAttribute("data-odr-sheet", String(nextId++));
      table.setAttribute("data-odr-sheet-name", name);
      sheetStep(
        { op: "insertSheet", index: op.index, name: name },
        function () {
          placeSheet(table, op.index);
        },
        function () {
          takeSheet(table);
        }
      );
      if (odr.chunks !== undefined) {
        table.querySelectorAll(".odr-chunk").forEach(function (chunk) {
          odr.chunks.observe(chunk);
        });
      }
      return table;
    }
    if (!isIndex(op.sheet, editors.length)) {
      return null;
    }
    table = editors[op.sheet].sheet.table;
    // a table that leaves its place blurs the cell editor, which would commit
    editors[op.sheet].close();
    if (op.op === "removeSheet") {
      var kept = (template.getAttribute("data-odr-kept") || "").split(" ");
      if (
        editors.length === 1 ||
        kept.indexOf(table.getAttribute("data-odr-sheet")) !== -1
      ) {
        return null;
      }
      sheetStep(
        { op: "removeSheet", sheet: op.sheet },
        function () {
          takeSheet(table);
        },
        function () {
          placeSheet(table, op.sheet);
        }
      );
      return table;
    }
    if (!isIndex(op.index, editors.length)) {
      return null;
    }
    if (op.index !== op.sheet) {
      sheetStep(
        { op: "moveSheet", sheet: op.sheet, index: op.index },
        function () {
          placeSheet(table, op.index);
        },
        function () {
          placeSheet(table, op.sheet);
        }
      );
    }
    return table;
  }

  /// Runs @p apply as the step on @p table that @p ops are.
  function strokeStep(table, ops, apply, revert) {
    apply();
    shared.record({
      sheet: editorOfTable.get(table).index(),
      table: table,
      replay: function (move) {
        move();
        odr.editing.changed();
      },
      ops: ops,
      undo: revert,
      redo: apply,
    });
    odr.editing.changed();
  }

  /// Draws @p stroke in @p layer as the element @p id.
  function insertStroke(layer, stroke, id) {
    var table = layer.closest(".odr-sheet");
    var frame = odr.editing.strokeFrame(stroke);
    frame.setAttribute("data-odr-id", id);
    strokeStep(
      table,
      [
        {
          op: "insertStroke",
          id: id,
          sheet: editorOfTable.get(table).index(),
          points: stroke.points,
          color: stroke.color,
          width: stroke.width,
        },
      ],
      function () {
        layer.appendChild(frame);
      },
      function () {
        frame.remove();
      }
    );
  }

  /// The id @p frame states: a number the render wrote, else a created id.
  function strokeId(frame) {
    var id = frame.getAttribute("data-odr-id");
    return /^[0-9]+$/.test(id) ? Number(id) : id;
  }

  /// Takes @p frames, lines of one sheet, as one step.
  function eraseStrokes(frames) {
    var layer = frames[0].parentNode;
    var taken = frames.map(function (frame) {
      return { frame: frame, layer: layer, next: null };
    });
    strokeStep(
      layer.closest(".odr-sheet"),
      frames.map(function (frame) {
        return { op: "removeElement", id: strokeId(frame) };
      }),
      function () {
        taken.forEach(function (one) {
          one.next = one.frame.nextSibling;
          shared.erased.set(strokeId(one.frame), one);
          one.frame.remove();
        });
      },
      function () {
        // backwards, as each `next` is what stood there as it went
        taken.slice().reverse().forEach(putBack);
      }
    );
  }

  function putBack(taken) {
    var next = taken.next;
    taken.layer.insertBefore(
      taken.frame,
      next !== null && next.parentNode === taken.layer ? next : null
    );
  }

  /// Applies another participant's @p op on a drawn line; false where it
  /// cannot.
  function applyStrokeOp(op) {
    if (op.op === "insertStroke") {
      if (!isIndex(op.sheet, editors.length)) {
        return false;
      }
      insertStroke(layerOf(editors[op.sheet].sheet.table), op, op.id);
      return true;
    }
    if (op.op === "restoreElement") {
      var taken = shared.erased.get(op.id);
      if (taken === undefined || taken.frame.isConnected) {
        return false;
      }
      strokeStep(
        taken.layer.closest(".odr-sheet"),
        [op],
        function () {
          putBack(taken);
        },
        function () {
          taken.frame.remove();
        }
      );
      return true;
    }
    var frame = Array.prototype.find.call(
      document.querySelectorAll(".odr-sheet-shapes > .odr-stroke[data-odr-id]"),
      function (one) {
        return strokeId(one) === op.id;
      }
    );
    if (frame === undefined) {
      return false;
    }
    eraseStrokes([frame]);
    return true;
  }

  function layerOf(table) {
    return table.querySelector(".odr-sheet-shapes");
  }

  var strokes = {
    offered: function () {
      return (
        odr.editing.scope() !== "paragraph" &&
        document.body.getAttribute("data-odr-inserts") === null
      );
    },
    ready: function (detail) {
      if (!odr.editing.isEnabled()) {
        return false;
      }
      var reason = !odr.editing.isEditable()
        ? "readOnly"
        : odr.editing.scope() === "paragraph"
          ? "outOfScope"
          : !strokes.offered()
            ? "unsupportedEdit"
            : null;
      if (reason !== null) {
        odr.editing.refuse(reason, detail);
        return false;
      }
      onEach("finish")();
      return true;
    },
    layerAt: function (event) {
      var table = event.target.closest(".odr-sheet");
      return table === null ||
        event.target.closest(
          ".odr-sheet-head,.odr-sheet-row-header," +
            ".odr-sheet-grid-ruler,.odr-sheet-grid-gutter"
        ) !== null
        ? null
        : layerOf(table);
    },
    insert: function (layer, stroke) {
      insertStroke(layer, stroke, shared.client + ":" + ++shared.lastMinted);
    },
    erase: eraseStrokes,
  };

  /// A host's sheet gesture. Without a `sheet` it is about the active one.
  function sheetGesture(kind) {
    return function (request) {
      var current = active();
      current.finish();
      if (!odr.editing.isEnabled()) {
        return false;
      }
      var op = { op: kind };
      if (kind === "insertSheet") {
        op.index = request.index === undefined ? current.index() + 1 : request.index;
        op.name = request.name;
      } else {
        op.sheet = request.sheet === undefined ? current.index() : request.sheet;
        op.index = request.index;
      }
      var table = runSheetOp(op);
      if (table === null) {
        odr.editing.refuse("unsupportedEdit", {
          sheet: op.sheet === undefined ? null : op.sheet,
        });
        return false;
      }
      if (kind !== "removeSheet") {
        odr.activateSheet(table);
        // under a single-page layout, the sheet becomes the one shown
        if (odr.chunks !== undefined) {
          odr.chunks.show(table);
        }
        table.scrollIntoView({ block: "nearest" });
      }
      return true;
    };
  }

  /// The op that takes @p op back, null for one that has none: a deleted row
  /// or column, a removed sheet, or one in `partial` does not say what it held.
  function invertOp(op) {
    if (shared.partial.has(op)) {
      return null;
    }
    var inverse = Object.assign({}, op);
    switch (op.op) {
      case "setCell":
        inverse.from = op.value;
        inverse.value = op.from;
        return inverse;
      case "setCellStyle":
      case "setRowStyle":
      case "setColumnStyle":
        inverse.from = op.style;
        inverse.style = op.from;
        return inverse;
      case "insertRows":
        inverse.op = "deleteRows";
        return inverse;
      case "insertColumns":
        inverse.op = "deleteColumns";
        return inverse;
      case "insertSheet":
        return { op: "removeSheet", sheet: op.index };
      case "moveSheet":
        return { op: "moveSheet", sheet: op.index, index: op.sheet };
      case "insertStroke":
      case "restoreElement":
        return { op: "removeElement", id: op.id };
      case "removeElement":
        return { op: "restoreElement", id: op.id };
      default:
        return null;
    }
  }

  function editorOf(index) {
    for (var i = 0; i < editors.length; ++i) {
      if (editors[i].index() === index) {
        return editors[i];
      }
    }
    return null;
  }

  /// Suspends the open editor for @p ops, null for ones that are not known.
  /// The function it answers resumes it past the ops that ran.
  function suspendAll(ops) {
    var moves =
      ops === null ||
      ops.some(function (op) {
        return /(Rows|Columns|Sheet)$/.test(op.op);
      });
    var resumes = editors.map(function (editor) {
      return editor.suspend(moves);
    });
    return function (ran) {
      resumes.forEach(function (resume) {
        resume(ran);
      });
    };
  }

  /// Applies another participant's @p ops, whole or not at all. The page's
  /// own undo history ends there.
  function applyRemote(ops) {
    var resume = suspendAll(ops);
    var start = shared.history.length;
    var applied = true;
    shared.remote = true;
    try {
      for (var i = 0; i < ops.length && applied; ++i) {
        if (/Sheet$/.test(ops[i].op)) {
          applied = runSheetOp(ops[i]) !== null;
          continue;
        }
        if (shared.isStrokeOp(ops[i])) {
          applied = applyStrokeOp(ops[i]);
          continue;
        }
        var editor = editorOf(ops[i].sheet);
        applied = editor !== null && editor.apply(ops[i]);
      }
    } catch (error) {
      applied = false;
    }
    if (!applied) {
      while (shared.history.length > start) {
        shared.history.pop().undo();
      }
    }
    shared.remote = false;
    if (applied) {
      shared.floor = shared.history.length;
      shared.undone = [];
    }
    shared.repaint();
    odr.editing.changed();
    resume(applied ? ops : []);
    return applied;
  }

  // The editor of the sheet the reader is in, which `odr.sheet` answers for.
  function active() {
    for (var i = 0; i < editors.length; ++i) {
      if (editors[i].sheet === odr.sheet) {
        return editors[i];
      }
    }
    return editors[0];
  }

  function onEach(name) {
    return function (argument) {
      editors.forEach(function (editor) {
        editor[name](argument);
      });
    };
  }

  shared.captureFormulas = onEach("captureFormulas");
  shared.repaint = onEach("repaint");

  function onActive(name) {
    return function (first, second) {
      return active()[name](first, second);
    };
  }

  /// Loads the evaluator the page carries, which an edit or `enable` does
  /// too. Resolves to whether the page computes its formula cells.
  odr.editing.loadFormulas = function () {
    return Promise.all(
      editors.map(function (editor) {
        return editor.loadFormulas();
      })
    ).then(function (loaded) {
      return loaded.indexOf(true) !== -1;
    });
  };
  /// Merged into what is set, on every sheet; an unknown key throws.
  odr.editing.setSheetOptions = function (value) {
    onEach("setOptions")(value);
    Object.assign(sheetOptions, value);
  };
  odr.editing.getSheetOptions = onActive("getOptions");
  /// The lock on the cell at (@p column, @p row), or null where it has none.
  odr.editing.lockAt = onActive("lockAt");
  /// Whether the cell at (@p column, @p row) refuses a write, which is also
  /// what tells the host.
  odr.editing.refuseAt = onActive("refuseAt");
  /// Opens the editor over a cell, as a double click does.
  odr.editing.editAt = onActive("editAt");

  odr.editing.attach({
    finish: onEach("finish"),
    /// What an open editor holds, which the log takes once it closes.
    pending: function () {
      return [].concat.apply(
        [],
        editors.map(function (editor) {
          return editor.pending();
        })
      );
    },
    // A cell nothing can commit must keep no overlay open over it.
    disable: onEach("close"),
    operations: function () {
      return editors[0].coalesced(true);
    },
    canUndo: function () {
      return shared.history.length > shared.floor;
    },
    canRedo: function () {
      return shared.undone.length > 0;
    },
    /// Takes the last step back, on whichever sheet; false where there is
    /// none.
    undo: function () {
      if (shared.history.length <= shared.floor) {
        return false;
      }
      var entry = shared.history[shared.history.length - 1];
      var inverse = shared.connected ? odr.editing.inverseOf(entry.ops, invertOp) : [];
      if (inverse === null) {
        odr.editing.refuse("unsupportedEdit", { sheet: entry.sheet });
        return false;
      }
      shared.history.pop();
      shared.undone.push(entry);
      entry.replay(entry.undo);
      shared.sent.remember(odr.editing.submit(inverse), inverse, function () {
        shared.undone.splice(shared.undone.lastIndexOf(entry), 1);
        shared.history.push(entry);
        entry.redo();
      });
      return true;
    },
    redo: function () {
      if (shared.undone.length === 0) {
        return false;
      }
      var entry = shared.undone.pop();
      shared.history.push(entry);
      entry.replay(entry.redo);
      shared.sent.remember(odr.editing.submit(entry.ops), entry.ops, function () {
        shared.history.splice(shared.history.lastIndexOf(entry), 1);
        shared.undone.push(entry);
        entry.undo();
      });
      return true;
    },
    strokes: strokes,
    connect: function (id) {
      shared.connected = true;
      shared.client = id;
      if (shared.undone.length > 0) {
        // what they drew has another client's id
        shared.undone = [];
        odr.editing.changed();
      }
      shared.sent.clear();
    },
    disconnect: function () {
      shared.connected = false;
      shared.sent.clear();
    },
    acknowledged: shared.sent.acknowledged,
    applyRemote: applyRemote,
    presence: function () {
      return active().presence();
    },
    resolveSelection: function (selection) {
      var editor = selection.sheet === undefined ? null : editorOf(selection.sheet);
      return editor === null ? null : editor.resolveSelection(selection);
    },
    rebase: shared.sent.rebase,
    rollback: function (transactions) {
      var ops = shared.sent.inverses(transactions);
      var resume = suspendAll(ops);
      var taken = shared.sent.rollback(transactions);
      shared.repaint();
      odr.editing.changed();
      resume(ops);
      return taken;
    },
    insertSheet: sheetGesture("insertSheet"),
    removeSheet: sheetGesture("removeSheet"),
    moveSheet: sheetGesture("moveSheet"),
    formats: function () {
      return document.body.getAttribute("data-odr-sheet-styles") === "false"
        ? []
        : ["bold", "italic", "underline", "strikethrough", "color", "fill", "size", "align"];
    },
    supports: function (gesture) {
      if (/Sheet$/.test(gesture)) {
        return template !== null;
      }
      return (
        (gesture !== "format" && gesture !== "toggle") ||
        document.body.getAttribute("data-odr-sheet-styles") !== "false"
      );
    },
    format: onActive("format"),
    toggle: onActive("toggle"),
    insertRows: onActive("insertRows"),
    deleteRows: onActive("deleteRows"),
    insertColumns: onActive("insertColumns"),
    deleteColumns: onActive("deleteColumns"),
    enable: onEach("enable"),
    committed: function () {
      onEach("takeGiven")();
      // every sheet reads the log it saved, then it goes, then the marks
      editors.forEach(function (editor) {
        editor.committed();
      });
      shared.history = [];
      shared.undone = [];
      shared.floor = 0;
      shared.repaint();
    },
  });
})(function (table, shared) {
  "use strict";

  var odr = (window.odr = window.odr || {});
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

  var STYLE_OPS = ["setCellStyle", "setRowStyle", "setColumnStyle"];
  /// The axis a row or column op moves along.
  var STRUCTURE_OPS = {
    insertRows: "row",
    deleteRows: "row",
    insertColumns: "column",
    deleteColumns: "column",
  };

  /// Whether two style ops reach a cell in common. An absent axis is a whole
  /// row or column.
  function overlaps(one, other) {
    return (
      (one.column === undefined ||
        other.column === undefined ||
        one.column === other.column) &&
      (one.row === undefined || other.row === undefined || one.row === other.row)
    );
  }

  /// The name of the sheet in @p other, as the file spells it.
  function statedName(other) {
    return other.getAttribute("data-odr-sheet-name") || "";
  }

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

  /// The document's decimal separator, defaulting to `.`.
  var DECIMAL = (function () {
    var locale = document.body.getAttribute("data-odr-locale");
    try {
      var parts = new Intl.NumberFormat(locale || "en").formatToParts(1.5);
      for (var i = 0; i < parts.length; ++i) {
        if (parts[i].type === "decimal") {
          return parts[i].value;
        }
      }
    } catch (e) {
      // a tag the browser does not know
    }
    return ".";
  })();
  var NUMBER = new RegExp(
    "^[+-]?([0-9]+(D[0-9]*)?|D[0-9]+)([eE][+-]?[0-9]+)?$".replace(
      /D/g,
      DECIMAL.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")
    )
  );

  // A date is typed in the document's order, else the reader's: a file that
  // states no locale has no order of its own. Gregorian and Latin digits, so
  // what `spell` writes `parse` reads back.
  var DATE_FORMAT = (function () {
    var options = {
      year: "numeric",
      month: "numeric",
      day: "numeric",
      timeZone: "UTC",
      calendar: "gregory",
      numberingSystem: "latn",
    };
    var locale =
      document.body.getAttribute("data-odr-locale") ||
      navigator.language ||
      "en-US";
    try {
      return new Intl.DateTimeFormat(locale, options);
    } catch (e) {
      return new Intl.DateTimeFormat("en-US", options);
    }
  })();

  /// The order of day, month and year, as `dmy`, and the sign between them.
  var DATE_ORDER = (function () {
    var order = "";
    var separator = null;
    DATE_FORMAT.formatToParts(Date.UTC(2025, 10, 22)).forEach(function (part) {
      if (part.type === "day" || part.type === "month" || part.type === "year") {
        order += part.type.charAt(0);
      } else if (part.type === "literal" && separator === null) {
        separator = part.value.trim() || part.value;
      }
    });
    return order.length === 3 && separator !== null
      ? { order: order, separator: separator }
      : { order: "mdy", separator: "/" };
  })();

  function escaped(text) {
    return text.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
  }

  var ISO_DATE = /^(\d{4})-(\d{1,2})-(\d{1,2})$/;
  var LOCAL_DATE = new RegExp(
    "^(\\d{1,4})\\s*S\\s*(\\d{1,2})\\s*S\\s*(\\d{1,4})\\s*S?$".replace(
      /S/g,
      escaped(DATE_ORDER.separator)
    )
  );
  var TIME =
    /^(-?)(\d{1,4}):(\d{2})(?::(\d{2})(?:[.,](\d{1,3}))?)?(?:\s*([ap])\.?m?\.?)?$/i;

  /// Days since 1899-12-30, or null where the date is none.
  function civilDays(year, month, day) {
    var date = new Date(0);
    date.setUTCFullYear(year, month - 1, day);
    if (
      date.getUTCFullYear() !== year ||
      date.getUTCMonth() !== month - 1 ||
      date.getUTCDate() !== day
    ) {
      return null;
    }
    return date.getTime() / 86400000 + 25569;
  }

  /// A typed date as days since 1899-12-30; a two-digit year below 30 is 20xx,
  /// as Excel reads one.
  function readDate(text) {
    var iso = ISO_DATE.exec(text);
    if (iso !== null) {
      return civilDays(Number(iso[1]), Number(iso[2]), Number(iso[3]));
    }
    var local = LOCAL_DATE.exec(text);
    if (local === null) {
      return null;
    }
    var parts = {};
    for (var i = 0; i < 3; ++i) {
      parts[DATE_ORDER.order.charAt(i)] = local[i + 1];
    }
    var year = Number(parts.y);
    if (parts.y.length <= 2) {
      year += year < 30 ? 2000 : 1900;
    }
    return civilDays(year, Number(parts.m), Number(parts.d));
  }

  /// A typed time as days; an hour past 23 or a sign is a duration, without
  /// `AM`/`PM`.
  function readTime(text) {
    var time = TIME.exec(text);
    if (time === null) {
      return null;
    }
    var hours = Number(time[2]);
    var minutes = Number(time[3]);
    var seconds = Number(time[4] || 0) + Number("0." + (time[5] || "0"));
    if (minutes > 59 || seconds >= 60) {
      return null;
    }
    if (time[6] !== undefined) {
      if (time[1] !== "" || hours < 1 || hours > 12) {
        return null;
      }
      hours = (hours % 12) + (time[6].toLowerCase() === "p" ? 12 : 0);
    }
    var result = (hours * 3600 + minutes * 60 + seconds) / 86400;
    return time[1] !== "" ? -result : result;
  }

  /// A date, a time, or a date and a time, or null.
  function readMoment(text) {
    var date = readDate(text);
    if (date !== null) {
      return { type: "date", number: date };
    }
    var time = readTime(text);
    if (time !== null) {
      return { type: "time", number: time };
    }
    // a date can hold spaces, `2. 1. 2025`, and so can a time, `6:00 PM`
    for (var split = text.search(/\s/); split > 0; ) {
      date = readDate(text.slice(0, split));
      time = readTime(text.slice(split).trim());
      if (date !== null && time !== null && time >= 0 && time < 1) {
        return { type: "date", number: date + time };
      }
      var next = text.slice(split + 1).search(/\s/);
      split = next < 0 ? -1 : split + 1 + next;
    }
    return null;
  }

  /// Parses numbers and, on styled sheets, locale dates/times. Other input
  /// stays text; a leading apostrophe forces text.
  function parse(text) {
    var quoted = text.charAt(0) === "'";
    var content = quoted ? text.slice(1) : text;
    if (content === "") {
      return { type: "empty" };
    }
    var number = Number(content.replace(DECIMAL, "."));
    if (!quoted && NUMBER.test(content) && Number.isFinite(number)) {
      return {
        type: "number",
        number: number,
        text: content,
      };
    }
    var moment = quoted || !styles ? null : readMoment(content);
    if (moment !== null) {
      moment.text = content;
      return moment;
    }
    return { type: "string", text: content };
  }

  function twoDigits(value) {
    return (value < 10 ? "0" : "") + value;
  }

  /// @p seconds as `h:mm`, with seconds where it has them.
  function spellTime(seconds) {
    var magnitude = Math.abs(seconds);
    var result =
      (seconds < 0 ? "-" : "") +
      Math.floor(magnitude / 3600) +
      ":" +
      twoDigits(Math.floor(magnitude / 60) % 60);
    return magnitude % 60 !== 0
      ? result + ":" + twoDigits(magnitude % 60)
      : result;
  }

  /// A date or a time as the locale writes one, which `parse` reads back.
  function spellMoment(value) {
    // rounded as a whole, so 23:59:59.6 is the next day
    var seconds = Math.round(value.number * 86400);
    if (value.type === "time") {
      return spellTime(seconds);
    }
    var days = Math.floor(seconds / 86400);
    var date = DATE_FORMAT.format(new Date((days - 25569) * 86400000));
    var time = seconds - days * 86400;
    return time > 0 ? date + " " + spellTime(time) : date;
  }

  /// What the editor opens on: a formatted number its value, and a string
  /// that would not read back as itself the `'` that keeps it one.
  function spell(value) {
    if (value.type === "empty") {
      return "";
    }
    var text = value.text;
    if (value.type === "number" && !same(parse(text), value)) {
      return String(value.number).replace(".", DECIMAL);
    }
    if (
      (value.type === "date" || value.type === "time") &&
      !same(parse(text), value)
    ) {
      return spellMoment(value);
    }
    if (
      value.type === "string" &&
      (text.charAt(0) === "=" || !same(parse(text), value))
    ) {
      return "'" + text;
    }
    return text;
  }

  /// Replaces the characters @p swaps names outside a quoted string, a quoted
  /// sheet name and an array constant, which keeps the spelling of an `<f>`.
  /// The decimal sign @p decimal is one only ahead of a digit, so `STDEV.S`
  /// keeps its dot.
  function swapped(text, swaps, decimal) {
    var result = "";
    var quote = null;
    var braces = 0;
    for (var i = 0; i < text.length; ++i) {
      var c = text.charAt(i);
      if (quote !== null) {
        quote = c === quote ? null : quote;
      } else if (c === '"' || c === "'") {
        quote = c;
      } else if (c === "{" || c === "}") {
        braces += c === "{" ? 1 : -1;
      } else if (
        braces === 0 &&
        swaps[c] !== undefined &&
        (c !== decimal || /[0-9]/.test(text.charAt(i + 1)))
      ) {
        c = swaps[c];
      }
      result += c;
    }
    return result;
  }

  /// A formula as an `<f>` spells it, the way the locale types it: where the
  /// decimal sign is `,`, a `;` goes between the arguments.
  function localized(input) {
    return DECIMAL === ","
      ? swapped(input, { ",": ";", ".": "," }, ".")
      : input;
  }

  /// What @p typed spells as an `<f>` does. `;` between arguments is taken in
  /// every locale.
  function delocalized(typed) {
    return DECIMAL === ","
      ? swapped(typed, { ";": ",", ",": "." }, ",")
      : swapped(typed, { ";": "," }, null);
  }

  /// Two numbers are the same where their values are, whatever the text, and
  /// two dates or times within half a second, the precision `spell` writes.
  function same(one, other) {
    if (one.type !== other.type) {
      return false;
    }
    switch (one.type) {
      case "empty":
        return true;
      case "number":
        return one.number === other.number;
      case "date":
      case "time":
        return Math.abs(one.number - other.number) < 0.5 / 86400;
      default:
        return one.text === other.text;
    }
  }

  /// What a cell held as an op's `from`: its formula where it states one,
  /// else its value as `setCell` spells one.
  function fromValue(before, formula) {
    if (formula.formula !== null) {
      return { type: "formula", formula: formula.formula };
    }
    switch (before.type) {
      case "empty":
      case "number":
      case "date":
      case "time":
      case "string":
        return before;
      default:
        return { type: "string", text: before.text || "" };
    }
  }

  function valueBefore(column, row) {
    return fromValue(
      sheetApi.valueAt(column, row),
      formulaOf(sheetApi.cellAt(column, row))
    );
  }

  /// Whether the cell at a position holds @p value already.
  function holds(column, row, value) {
    var formula = formulaOf(sheetApi.cellAt(column, row)).formula;
    return value.type === "formula"
      ? formula === value.formula
      : formula === null && same(sheetApi.valueAt(column, row), value);
  }

  /// The formula a cell states, and what it reads, both null for none.
  function formulaOf(cell) {
    return {
      formula: cell.getAttribute("data-odr-formula"),
      reads: cell.getAttribute("data-odr-reads"),
    };
  }

  function setAttribute(cell, name, value) {
    if (value === null) {
      cell.removeAttribute(name);
    } else {
      cell.setAttribute(name, value);
    }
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
          steps.slice().reverse().forEach(function (step) {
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
      }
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
              namesAfter(coalesced())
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
      formulaBefore.formula !== null || shownBefore.type === before.type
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

  function bound(text) {
    return text === "*" ? Infinity : Number(text);
  }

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

  /// The columns and rows an array formula fills from @p cell, null for a
  /// cell that states none.
  function arrayOf(cell) {
    var stated = cell.getAttribute("data-odr-array");
    if (stated === null) {
      return null;
    }
    var parts = stated.split(",");
    return { columns: Number(parts[0]), rows: Number(parts[1]) };
  }

  /// The positions @p entry fills: its own, and every other cell of its
  /// array formula.
  function positionsOf(entry) {
    if (entry.array === null) {
      return [entry.at];
    }
    var result = [];
    for (var row = 0; row < entry.array.rows; ++row) {
      for (var column = 0; column < entry.array.columns; ++column) {
        result.push({
          column: entry.at.column + column,
          row: entry.at.row + row,
        });
      }
    }
    return result;
  }

  /// What an array formula's @p result puts at (@p column, @p row) of its
  /// range: a single row or column repeats, and past the result is `#N/A`.
  function spread(result, column, row) {
    var c = result.columns === 1 ? 0 : column;
    var r = result.rows === 1 ? 0 : row;
    if (c >= result.columns || r >= result.rows) {
      return { type: "error", text: "#N/A" };
    }
    return result.cells[r * result.columns + c];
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
        formulas.module.move(formula, formulas.syntax, op.sheetName, op, on)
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
            name.sheet === null ? null : undefined
          );
        }
      });
      return { name: name.name, sheet: name.sheet, expression: expression };
    });
  }

  function readsAny(entry, positions) {
    for (var i = 0; i < entry.reads.length; ++i) {
      var box = entry.reads[i];
      for (var j = 0; j < positions.length; ++j) {
        var at = positions[j];
        if (
          at.column >= box[0] &&
          at.column <= box[1] &&
          at.row >= box[2] &&
          at.row <= box[3]
        ) {
          return true;
        }
      }
    }
    return false;
  }

  /// Where a row or column @p index goes under a row or column op along its
  /// axis, null where a delete takes it. An unbounded one stays unbounded.
  function movedIndex(op, index) {
    var edge = op[STRUCTURE_OPS[op.op]];
    if (index < edge) {
      return index;
    }
    if (op.op.indexOf("insert") === 0) {
      return index + op.count;
    }
    return index < edge + op.count ? null : index - op.count;
  }

  /// What @p first to @p last span after the op, as the library moves a
  /// range: null where a delete takes all of them.
  function movedSpan(op, first, last) {
    var edge = op[STRUCTURE_OPS[op.op]];
    var inserts = op.op.indexOf("insert") === 0;
    if (!inserts && first >= edge && last < edge + op.count) {
      return null;
    }
    var from = movedIndex(op, first);
    var to = movedIndex(op, last);
    return [from === null ? edge : from, to === null ? edge - 1 : to];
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
        document.body.getAttribute("data-odr-formula-settings") || "{}"
      );
      names = JSON.parse(
        document.body.getAttribute("data-odr-formula-names") || "[]"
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
            shown[1]
          );
          repaintStale();
          return true;
        },
        function () {
          formulas = null;
          return false;
        }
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
        false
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

  /// The deepest a formula cell the page has no result for computes inside
  /// another. Each level nests an evaluation in the wasm stack.
  var NESTING = 16;

  /// For each of the @p marked entries, the ones it reads, itself too.
  function readsOf(marked) {
    var byPosition = new Map();
    marked.forEach(function (entry, i) {
      positionsOf(entry).forEach(function (at) {
        byPosition.set(at.column + "," + at.row, i);
      });
    });
    return marked.map(function (entry) {
      var seen = new Set();
      entry.reads.forEach(function (box) {
        var area = (box[1] - box[0] + 1) * (box[3] - box[2] + 1);
        if (area <= marked.length) {
          for (var row = box[2]; row <= box[3]; ++row) {
            for (var column = box[0]; column <= box[1]; ++column) {
              var j = byPosition.get(column + "," + row);
              if (j !== undefined) {
                seen.add(j);
              }
            }
          }
          return;
        }
        marked.forEach(function (other, j) {
          if (readsAny({ reads: [box] }, positionsOf(other))) {
            seen.add(j);
          }
        });
      });
      return seen;
    });
  }

  /// The @p marked entries, each after the marked ones it reads, so no
  /// evaluation nests in another. The ones this cannot order come last: a
  /// cycle, and a read of all of the sheet that looks like one.
  function inOrder(marked) {
    var dependents = marked.map(function () {
      return [];
    });
    var waits = marked.map(function () {
      return 0;
    });
    readsOf(marked).forEach(function (seen, i) {
      // a cell has no result while it computes, so reading itself gives
      // no answer, and a read of all its sheet still computes
      seen.forEach(function (j) {
        if (j !== i) {
          dependents[j].push(i);
          ++waits[i];
        }
      });
    });
    var result = [];
    var ready = [];
    waits.forEach(function (count, i) {
      if (count === 0) {
        ready.push(i);
      }
    });
    while (ready.length > 0) {
      var next = ready.pop();
      result.push(marked[next]);
      dependents[next].forEach(function (i) {
        if (--waits[i] === 0) {
          ready.push(i);
        }
      });
    }
    marked.forEach(function (entry, i) {
      if (waits[i] > 0) {
        result.push(entry);
      }
    });
    return result;
  }

  /// The groups of the @p marked entries that read each other, each after
  /// the groups it reads (Kosaraju), as a recalculation iterates them.
  function cyclesOf(marked) {
    var reads = readsOf(marked);
    var readers = marked.map(function () {
      return [];
    });
    reads.forEach(function (seen, i) {
      seen.forEach(function (j) {
        readers[j].push(i);
      });
    });
    var finished = [];
    var seen = marked.map(function () {
      return false;
    });
    marked.forEach(function (entry, start) {
      if (seen[start]) {
        return;
      }
      seen[start] = true;
      var stack = [[start, Array.from(reads[start])]];
      while (stack.length > 0) {
        var top = stack[stack.length - 1];
        if (top[1].length > 0) {
          var j = top[1].pop();
          if (!seen[j]) {
            seen[j] = true;
            stack.push([j, Array.from(reads[j])]);
          }
        } else {
          finished.push(top[0]);
          stack.pop();
        }
      }
    });
    // over who reads each, latest finished first, gives the groups that
    // nothing reads first, so the list turns over at the end
    var placed = marked.map(function () {
      return false;
    });
    var result = [];
    finished.reverse().forEach(function (start) {
      if (placed[start]) {
        return;
      }
      placed[start] = true;
      var group = [];
      var pending = [start];
      while (pending.length > 0) {
        var i = pending.pop();
        group.push(i);
        readers[i].forEach(function (j) {
          if (!placed[j]) {
            placed[j] = true;
            pending.push(j);
          }
        });
      }
      if (group.length > 1 || reads[start].has(start)) {
        group.sort(function (a, b) {
          var one = marked[a].at;
          var other = marked[b].at;
          return one.row - other.row || one.column - other.column;
        });
        result.push(
          group.map(function (i) {
            return marked[i];
          })
        );
      }
    });
    return result.reverse();
  }

  /// How far apart two steps of a cycle leave a cell: infinite where they
  /// change what it is.
  function difference(before, after) {
    if (before.type === "number" && after.type === "number") {
      return Math.abs(after.number - before.number);
    }
    return JSON.stringify(before) === JSON.stringify(after) ? 0 : Infinity;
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
        source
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
        source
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
          return array === null
            ? null
            : spread(array, owner.column, owner.row);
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
            row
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
                  : shownValue(entry.cell, entry.at.column, entry.at.row)
              );
        iterated.set(
          entry.cell,
          held.type === "empty" ? { type: "number", number: 0 } : held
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
              difference(iterated.get(entry.cell), value)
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
        shownValue(entry.cell, entry.at.column, entry.at.row)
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
                  at.row - entry.at.row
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
        ? formulas.module.toInput(
            stated,
            formulas.syntax,
            formulas.locale
          )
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
      formulas.locale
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
        "end"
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
    if (lock === null && formulas === null && cell.hasAttribute("data-odr-formula")) {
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

  // ------------------------------------------------------------- formatting

  // A csv states no style.
  var styles = document.body.getAttribute("data-odr-sheet-styles") !== "false";
  var TOGGLES = ["bold", "italic", "underline", "strikethrough"];
  var KEYS = TOGGLES.concat(["color", "size", "fill", "align"]);

  /// `#rrggbb` for a computed `rgb(…)`, null for a transparent one.
  function hexOf(computed) {
    var match = /^rgba?\((\d+),\s*(\d+),\s*(\d+)(?:,\s*([\d.]+))?\)$/.exec(
      computed
    );
    if (match === null || (match[4] !== undefined && Number(match[4]) === 0)) {
      return null;
    }
    var hex = "#";
    for (var i = 1; i <= 3; ++i) {
      hex += ("0" + Number(match[i]).toString(16)).slice(-2);
    }
    return hex;
  }

  // `html::dark_fill`: the lightness mirrored in oklab into the band from
  // the dark page to the lightest ground its text reads on, the hue kept.
  function toLinear(c) {
    c /= 255;
    return c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
  }

  function toOklab(r, g, b) {
    r = toLinear(r);
    g = toLinear(g);
    b = toLinear(b);
    var l = Math.cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    var m = Math.cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    var s = Math.cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return [
      0.2104542553 * l + 0.793617785 * m - 0.0040720468 * s,
      1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s,
      0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s,
    ];
  }

  function toLinearRgb(lab) {
    var l = Math.pow(lab[0] + 0.3963377774 * lab[1] + 0.2158037573 * lab[2], 3);
    var m = Math.pow(lab[0] - 0.1055613458 * lab[1] - 0.0638541728 * lab[2], 3);
    var s = Math.pow(lab[0] - 0.0894841775 * lab[1] - 1.291485548 * lab[2], 3);
    return [
      4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
      -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
      -0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s,
    ];
  }

  function inGamut(rgb) {
    return rgb.every(function (c) {
      return c >= -1e-9 && c <= 1 + 1e-9;
    });
  }

  var PAGE = toOklab(0x16, 0x1b, 0x22);
  var LIGHTEST = 0.5;

  function darkFill(hex) {
    var source = toOklab(
      parseInt(hex.slice(1, 3), 16),
      parseInt(hex.slice(3, 5), 16),
      parseInt(hex.slice(5, 7), 16)
    );
    var t = 1 - source[0];
    var lab = [
      PAGE[0] + t * (LIGHTEST - PAGE[0]),
      PAGE[1] * (1 - t) + source[1],
      PAGE[2] * (1 - t) + source[2],
    ];
    if (!inGamut(toLinearRgb(lab))) {
      var low = 0;
      var high = 1;
      for (var i = 0; i < 20; ++i) {
        var mid = (low + high) / 2;
        if (inGamut(toLinearRgb([lab[0], lab[1] * mid, lab[2] * mid]))) {
          low = mid;
        } else {
          high = mid;
        }
      }
      lab = [lab[0], lab[1] * low, lab[2] * low];
    }
    return (
      "#" +
      toLinearRgb(lab)
        .map(function (c) {
          c = c <= 0.0031308 ? c * 12.92 : 1.055 * Math.pow(c, 1 / 2.4) - 0.055;
          var byte = Math.round(Math.min(Math.max(c, 0), 1) * 255);
          return ("0" + byte.toString(16)).slice(-2);
        })
        .join("")
    );
  }

  /// The blocks a cell's text sits in, the cell itself where it writes its
  /// string straight in.
  function holdersOf(cell) {
    var blocks = cell.querySelectorAll(":scope>x-p");
    return blocks.length > 0 ? Array.prototype.slice.call(blocks) : [cell];
  }

  /// The style the cell shows, as the wire spells it; computed, so what the
  /// hoisted classes give it counts.
  function styleOf(cell) {
    var text = cell.querySelector("x-s") || cell.querySelector("x-p") || cell;
    var computed = getComputedStyle(text);
    var lines = "";
    for (var node = text; node !== null; node = node.parentElement) {
      lines += " " + getComputedStyle(node).textDecorationLine;
      if (node === cell) {
        break;
      }
    }
    var weight = computed.fontWeight;
    var px = parseFloat(computed.fontSize);
    // the dark sheet paints `--odr-dark-fill`, and `--odr-fill` keeps the
    // colour it stands for
    var cellStyle = getComputedStyle(cell);
    var stated = cellStyle.getPropertyValue("--odr-fill").trim();
    var align = getComputedStyle(holdersOf(cell)[0]).textAlign;
    return {
      bold: weight === "bold" || Number(weight) >= 600,
      italic: computed.fontStyle === "italic" || computed.fontStyle === "oblique",
      underline: lines.indexOf("underline") !== -1,
      strikethrough: lines.indexOf("line-through") !== -1,
      color: hexOf(computed.color),
      size: isNaN(px) ? null : String(Math.round(px * 75) / 100) + "pt",
      fill:
        stated === ""
          ? hexOf(cellStyle.backgroundColor)
          : /^#[0-9a-f]{6}$/i.test(stated)
            ? stated.toLowerCase()
            : null,
      align:
        align === "center"
          ? "center"
          : align === "right" || align === "end"
            ? "right"
            : align === "left" || align === "start"
              ? "left"
              : null,
    };
  }

  /// The colour each interned cell style states, by its class, which
  /// `StyleRegistry` writes as `.c0.c0.c0`.
  function internedColors() {
    var colors = new Map();
    document.querySelectorAll("style").forEach(function (element) {
      // old WebViews give some elements no sheet
      if (element.sheet === null) {
        return;
      }
      Array.prototype.forEach.call(element.sheet.cssRules, function (rule) {
        var name = /^\.(\w+)\.\1\.\1$/.exec(rule.selectorText || "");
        if (name !== null && rule.style.color !== "") {
          colors.set(name[1], rule.style.color);
        }
      });
    });
    return colors;
  }

  /// The colour the text of @p cell states, null for automatic or none; the
  /// computed one is also what a fill or the dark sheet makes of it.
  function statedColor(cell, interned) {
    var node = cell.querySelector("x-s") || cell.querySelector("x-p") || cell;
    for (; ; node = node.parentElement) {
      var color = node.style.color;
      for (var i = 0; i < node.classList.length && color === ""; ++i) {
        color = interned.get(node.classList[i]) || "";
      }
      if (color !== "") {
        return hexOf(color);
      }
      if (node === cell) {
        return null;
      }
    }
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
          return sheetApi.rectOf([focus.column, focus.column], [focus.row, focus.row]);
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
    var target = last === undefined ? null : sheetApi.cellAt(last.focus.column, last.focus.row);
    // a row in a chunk the page has not filled yet; it fills them downwards
    var unfilled = last !== undefined && target === null && sheetApi.rectOf(
      [last.focus.column, last.focus.column],
      [last.focus.row, last.focus.row]
    ) === null;
    return {
      ranges: [],
      caret: null,
      boxes: boxes,
      target: target || table,
      away: unfilled && table.getBoundingClientRect().height > 0 ? "bottom" : undefined,
    };
  }

  /// The `style` attribute of the cell and of each element in it, which is
  /// all a format writes.
  function snapshot(cell) {
    return [cell]
      .concat(Array.prototype.slice.call(cell.querySelectorAll("x-p,x-s")))
      .map(function (node) {
        return { node: node, style: node.getAttribute("style") };
      });
  }

  function restore(shot) {
    for (var i = 0; i < shot.length; ++i) {
      if (shot[i].style === null) {
        shot[i].node.removeAttribute("style");
      } else {
        shot[i].node.setAttribute("style", shot[i].style);
      }
    }
  }

  /// Writes @p style onto the cell as the renderer would: the cell and every
  /// run in it take the text keys, the blocks take the lines and the
  /// alignment, and a fill carries the colour the dark sheet paints.
  function paintCell(cell, style) {
    var texts = [cell].concat(
      Array.prototype.slice.call(cell.querySelectorAll("x-p,x-s"))
    );
    var runs = cell.querySelectorAll("x-s");
    var holders = holdersOf(cell);
    var shown = styleOf(cell);
    texts.forEach(function (node) {
      if (style.bold !== undefined) {
        node.style.fontWeight = style.bold ? "bold" : "normal";
      }
      if (style.italic !== undefined) {
        node.style.fontStyle = style.italic ? "italic" : "normal";
      }
      if (style.color !== undefined) {
        node.style.color =
          style.color === null
            ? odr.editing.automaticColor(node)
            : style.color;
      }
      if (style.size !== undefined) {
        node.style.fontSize = style.size;
      }
    });
    if (style.underline !== undefined || style.strikethrough !== undefined) {
      var lines = [];
      if (style.underline !== undefined ? style.underline : shown.underline) {
        lines.push("underline");
      }
      if (
        style.strikethrough !== undefined
          ? style.strikethrough
          : shown.strikethrough
      ) {
        lines.push("line-through");
      }
      holders.forEach(function (node) {
        node.style.textDecorationLine =
          lines.length === 0 ? "none" : lines.join(" ");
      });
      for (var i = 0; i < runs.length; ++i) {
        runs[i].style.textDecorationLine = "none";
      }
    }
    if (style.align !== undefined) {
      // null follows the value type, also after a later write changes it
      holders.concat(holders[0] === cell ? [] : [cell]).forEach(function (node) {
        node.style.textAlign =
          style.align !== null
            ? style.align
            : node === cell
              ? "var(--odr-align-by-type)"
              : "inherit";
      });
    }
    if (style.fill !== undefined) {
      var fill = style.fill === null ? "transparent" : style.fill;
      cell.style.backgroundColor = fill;
      if (style.fill === null) {
        cell.style.setProperty("--odr-auto-color", "inherit");
      } else {
        var rgb = parseInt(style.fill.slice(1), 16);
        var dark = 299 * (rgb >> 16) + 587 * ((rgb >> 8) & 255) +
          114 * (rgb & 255) < 128000;
        cell.style.setProperty("--odr-auto-color", dark ? "#ffffff" : "initial");
      }
      cell.style.setProperty("--odr-fill", fill);
      cell.style.setProperty(
        "--odr-dark-fill",
        style.fill === null ? "transparent" : darkFill(style.fill)
      );
    }
  }

  var COLOR = /^#[0-9a-f]{6}$/i;
  var SIZE = /^[0-9]*\.?[0-9]+(pt|px|in|cm|mm|pc)$/;

  /// Whether @p style is one the op can carry.
  function valid(style) {
    return Object.keys(style).every(function (key) {
      var value = style[key];
      if (TOGGLES.indexOf(key) !== -1) {
        return typeof value === "boolean";
      }
      if (key === "color" || key === "fill") {
        return value === null || COLOR.test(value);
      }
      if (key === "size") {
        return SIZE.test(value);
      }
      if (key === "align") {
        return (
          value === null ||
          value === "left" ||
          value === "center" ||
          value === "right"
        );
      }
      return false;
    });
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
        before(cells[0].cell)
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
        ops.push(styleOp("setCellStyle", at.column, at.row, style, before(at.cell)));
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
    var span = range === null ? null : axis === "row" ? range.rows : range.columns;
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
            })
          );
    var cuts = runs.some(function (run) {
      return run.index !== null && cutsArray(axis, run.index, run.count, insert);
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

  /// @p rows as runs of neighbours, the last one first, so that deleting one
  /// moves none of the others.
  function runsOf(rows) {
    var runs = [];
    rows
      .slice()
      .sort(function (one, other) {
        return other - one;
      })
      .forEach(function (row) {
        var run = runs[runs.length - 1];
        if (run !== undefined && run.index === row + 1) {
          run.index = row;
          run.count += 1;
        } else {
          runs.push({ index: row, count: 1 });
        }
      });
    return runs;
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
          op: (insert ? "insert" : "delete") + (axis === "row" ? "Rows" : "Columns"),
          sheet: sheet,
        };
        op[axis] = run.index;
        op.count = run.count;
        return op;
      }),
      insert ? takeOut : putBack,
      insert ? putBack : takeOut
    );
    return true;
  }

  /// The cells @p op names: one, or each of a row or column the page shows.
  /// A cell of the grid past the content is made, and the step owns it.
  function cellsOf(op) {
    if (op.op === "setCellStyle") {
      var cell = sheetApi.cellAt(op.column, op.row);
      return cell === null ? [] : [{ cell: cell, column: op.column, row: op.row }];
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
      if (axis === "row" ? sheetApi.inGrid(0, index) : sheetApi.inGrid(index, 0)) {
        return true;
      }
      return moveLines(axis, op.op.indexOf("insert") === 0, [
        { index: index, count: op.count },
      ]);
    }
    if (op.op === "setCell") {
      if (op.value.type === "formula" && (formulas === null || formulas.module === null)) {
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
    if (axis !== null && (event.key === "+" || (event.shiftKey && event.key === "="))) {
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
          })
        );
      }
      // the results shown are the ones the save wrote
      computed.clear();
    },
    repaint: repaintStale,
  };
});
