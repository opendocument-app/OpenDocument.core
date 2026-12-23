// The sheet's editor, attached to `odr.editing`: the cell overlay, the locks,
// the `setCell` and `setCellStyle` ops. The mode itself is `editing.js`.
// Every sheet of the page gets an editor of `sheet.js` to itself. One
// history holds the steps of all of them in the order taken, because an op on
// one sheet can move what a formula on another names
// (`spreadsheet-editing.md`).
(function () {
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
    // a drawn line is `<client>:<n>`, as an element the text editor creates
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
        shared.sent.remember(
          odr.editing.submit(entry.ops),
          entry.ops,
          function () {
            entry.undo();
            shared.history.splice(shared.history.lastIndexOf(entry), 1);
          },
        );
      }
    },
  };
  var editors = Array.prototype.map.call(tables, function (table) {
    return odr.sheetEditor.bind(table, shared);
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
        editor = odr.sheetEditor.bind(api.table, shared);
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
      index < others.length ? others[index] : last.nextSibling,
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
        },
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
        },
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
        },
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
      },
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
      },
    );
  }

  function putBack(taken) {
    var next = taken.next;
    taken.layer.insertBefore(
      taken.frame,
      next !== null && next.parentNode === taken.layer ? next : null,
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
        },
      );
      return true;
    }
    var frame = Array.prototype.find.call(
      document.querySelectorAll(".odr-sheet-shapes > .odr-stroke[data-odr-id]"),
      function (one) {
        return strokeId(one) === op.id;
      },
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
            ".odr-sheet-grid-ruler,.odr-sheet-grid-gutter",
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
        op.index =
          request.index === undefined ? current.index() + 1 : request.index;
        op.name = request.name;
      } else {
        op.sheet =
          request.sheet === undefined ? current.index() : request.sheet;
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
      }),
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
        }),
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
      var inverse = shared.connected
        ? odr.editing.inverseOf(entry.ops, invertOp)
        : [];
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
      shared.sent.remember(
        odr.editing.submit(entry.ops),
        entry.ops,
        function () {
          shared.history.splice(shared.history.lastIndexOf(entry), 1);
          shared.undone.push(entry);
          entry.undo();
        },
      );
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
      var editor =
        selection.sheet === undefined ? null : editorOf(selection.sheet);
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
        : [
            "bold",
            "italic",
            "underline",
            "strikethrough",
            "color",
            "fill",
            "size",
            "align",
          ];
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
})();
