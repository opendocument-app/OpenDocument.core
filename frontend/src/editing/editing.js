// `odr.editing`: the editing mode, generic over the formats. A format's editor
// attaches to it. See `docs/design/editing.md` decisions 9 to 12.
(function () {
  "use strict";

  var odr = (window.odr = window.odr || {});
  var body = document.body;

  // An absent `data-odr-editable` is a render offering no editing, and answers
  // `readOnly` like a document that refuses one.
  var editable = body.getAttribute("data-odr-editable") === "true";
  var keyClasses = (body.getAttribute("data-odr-keyboard") || "").split(" ");

  var editing = false;
  var editors = [];
  var lastRefusal = null;

  // The codes are `odr::ErrorCode`, written into the page ahead of this
  // script. The message stays here: it is for a console, and nothing in this
  // library is localised.
  var codes = (odr.errorCodes = odr.errorCodes || {});
  var messages = {
    newLine: "a line break inside a paragraph is not supported",
    formula: "cell holds a formula",
    rich: "cell holds more than text",
    shapes: "cell holds a drawing",
    readOnly: "document cannot be edited",
    formulaInput: "typing a formula is not supported",
    unsupportedEdit: "this kind of edit is not supported",
    range: "an edit cannot reach over a picture or a table",
    unnameableEdit: "an edit landed where no operation can name it",
    outOfScope: "the edit reaches past what this page offers",
    sheetCut: "the sheet reaches past what this page renders",
    formulaInvalid: "the formula does not parse",
    array: "cell is part of an array formula",
    lastPage: "the last page cannot be removed",
    EditConflict: "another participant's edit took what this one changed",
  };

  /// Falls back to `readOnly` for a reason no script here states.
  function refusal(reason) {
    var known = Object.prototype.hasOwnProperty.call(messages, reason)
      ? reason
      : "readOnly";
    return { code: codes[known] || 0, message: messages[known] };
  }

  odr.onError = function (code, message) {
    console.error("error " + code + " message " + message);
  };
  odr.onEditRefused = function (event) {
    console.warn("edit refused " + event.code + ": " + event.message);
  };
  odr.onEditModeChange = function (event) {
    console.log("editing " + (event.editing ? "on" : "off"));
  };
  odr.onEditChange = function () {};
  odr.onCellsStale = function () {};
  odr.onSelectionChange = function () {};

  function fire(name, event) {
    if (typeof odr[name] === "function") {
      odr[name](event);
    }
  }

  /// Whether the scripts take a class of key event: `navigation` or
  /// `shortcuts`. `HtmlConfig` decides.
  odr.takesKeys = function (name) {
    return keyClasses.indexOf(name) !== -1;
  };

  /// Whether any editor answered @p name, given @p argument where there is
  /// one; the one attached last is asked first.
  function ask(name, argument) {
    for (var i = editors.length - 1; i >= 0; --i) {
      var editor = editors[i];
      if (typeof editor[name] === "function" && editor[name](argument)) {
        return true;
      }
    }
    return false;
  }

  function tell(name, argument) {
    for (var i = 0; i < editors.length; ++i) {
      if (typeof editors[i][name] === "function") {
        editors[i][name](argument);
      }
    }
  }

  // -------------------------------------------------------------- streaming

  // The host this page streams its transactions to, while one is connected:
  // the one transaction it waits on, the ones queued behind it and the one
  // the running task gathers. See `docs/design/collaborative-editing.md`
  // decision 3.
  var connection = null;

  // the page's wasm module, a promise once something asked for it
  var module = null;
  // V8 before Chrome 74 computes the module's sign extension wrong at times,
  // and crashes on a build without it
  var chrome = /\bChrome\/(\d+)\./.exec(navigator.userAgent);
  var oldEngine = chrome !== null && Number(chrome[1]) < 74;

  function runsModule() {
    return !oldEngine && typeof window.createOdrPage === "function";
  }

  function send() {
    if (connection.inFlight !== null || connection.queue.length === 0) {
      return;
    }
    var transaction = connection.queue.shift();
    connection.inFlight = transaction;
    connection.submit({
      type: "transaction",
      client: connection.client,
      id: transaction.id,
      base: connection.revision,
      version: 3,
      ops: transaction.ops,
    });
  }

  /// The ops that take @p ops back, last first; null where @p invert answers
  /// null for one.
  function inverseOf(ops, invert) {
    var inverse = [];
    for (var i = ops.length - 1; i >= 0; --i) {
      var op = invert(ops[i]);
      if (op === null) {
        return null;
      }
      inverse.push(op);
    }
    return inverse;
  }

  /// What an editor sent and the session has not answered yet, oldest first,
  /// each with how to take it back should the session refuse it: `takeBack`
  /// puts the page back, until another participant's edit lands after it; then
  /// `inverse`, the ops that take it back, rewritten past that edit, null where
  /// one has none. @p invert answers the op that takes one back, or null;
  /// @p apply runs ops on the page and answers whether it could.
  function sentLog(invert, apply) {
    var sent = [];
    return {
      clear: function () {
        sent = [];
      },
      /// Nothing where @p transaction is null: the page is not connected.
      remember: function (transaction, ops, takeBack) {
        if (transaction === null) {
          return;
        }
        sent.push({
          transaction: transaction,
          takeBack: takeBack,
          inverse: inverseOf(ops, invert),
          ops: ops,
        });
      },
      /// Whether an unanswered transaction puts in the element @p id.
      inserted: function (id) {
        return sent.some(function (entry) {
          return entry.ops.some(function (op) {
            return /^insert(?!Text$)/.test(op.op) && String(op.id) === id;
          });
        });
      },
      acknowledged: function (transaction) {
        sent = sent.filter(function (entry) {
          return entry.transaction > transaction;
        });
      },
      /// One take-back for what @p event's transaction sent, its inverse
      /// rewritten past the ops another participant's edit ran as after it.
      rebase: function (event) {
        var ops = [];
        var inverse = [];
        var at = -1;
        for (var i = sent.length - 1; i >= 0; --i) {
          if (sent[i].transaction === event.transaction) {
            inverse =
              inverse === null || sent[i].inverse === null
                ? null
                : inverse.concat(sent[i].inverse);
            ops = sent[i].ops.concat(ops);
            sent.splice(i, 1);
            at = i;
          }
        }
        if (at === -1) {
          return;
        }
        if (inverse !== null) {
          var moved = event.transform(inverse, event.ops, true);
          inverse = moved === null || moved.conflict ? null : moved.ops;
        }
        sent.splice(at, 0, {
          transaction: event.transaction,
          takeBack: null,
          inverse: inverse,
          ops: ops,
        });
      },
      /// The ops `rollback` of @p transactions runs, null where one has none.
      inverses: function (transactions) {
        return sent.reduceRight(function (ops, entry) {
          return transactions.indexOf(entry.transaction) === -1
            ? ops
            : ops === null || entry.inverse === null
              ? null
              : ops.concat(entry.inverse);
        }, []);
      },
      /// Takes back what the refused @p transactions sent, newest first. False
      /// where one has no inverse past another participant's edit.
      rollback: function (transactions) {
        var taken = true;
        for (var i = sent.length - 1; i >= 0; --i) {
          var entry = sent[i];
          if (transactions.indexOf(entry.transaction) !== -1) {
            sent.splice(i, 1);
            if (entry.takeBack !== null) {
              entry.takeBack();
            } else if (entry.inverse === null || !apply(entry.inverse)) {
              taken = false;
            }
            if (entry.inverse !== null) {
              movePeers(entry.inverse);
            }
          }
        }
        return taken;
      },
    };
  }

  /// The transactions the page has not had answered, oldest first.
  function unanswered() {
    return (connection.inFlight === null ? [] : [connection.inFlight]).concat(
      connection.queue,
    );
  }

  /// Rewrites the unanswered transactions to run after @p remote, which the
  /// session ordered before them, and answers @p remote rewritten to run
  /// after them, with where the first that conflicts sits, -1 for none. The
  /// session refuses that one, and the page takes it back with all after it;
  /// @p remote then runs after the ones before it.
  function rebase(remote) {
    var pending = unanswered();
    for (var i = 0; i < pending.length; ++i) {
      var mine = connection.transform(pending[i].ops, remote, true);
      var theirs = connection.transform(remote, pending[i].ops, false);
      if (
        mine === null ||
        theirs === null ||
        mine.conflict ||
        theirs.conflict
      ) {
        var reason =
          (mine && mine.conflict) || (theirs && theirs.conflict) || null;
        return { ops: remote, conflict: i, reason: reason };
      }
      pending[i].ops = mine.ops;
      remote = theirs.ops;
      // a transaction's inverse runs where the remote ops past it do
      tell("rebase", {
        transaction: pending[i].id,
        ops: remote,
        transform: connection.transform,
      });
    }
    return { ops: remote, conflict: -1 };
  }

  /// Takes back @p transactions, newest first; false where an editor could
  /// not, which ends the connection.
  function rollback(transactions) {
    var taken = true;
    for (var i = 0; i < editors.length; ++i) {
      if (
        typeof editors[i].rollback === "function" &&
        editors[i].rollback(transactions) === false
      ) {
        taken = false;
      }
    }
    if (!taken) {
      odr.onError(codes.unnameableEdit || 0, messages.unnameableEdit);
      odr.editing.disconnect();
    }
    return taken;
  }

  /// Ends the transaction the running task gathered: a gesture's steps are
  /// recorded in one task, and travel, apply and fail together.
  function flush() {
    if (connection === null || connection.outgoing === null) {
      return;
    }
    connection.queue.push(connection.outgoing);
    connection.outgoing = null;
    send();
  }

  var later =
    typeof queueMicrotask === "function"
      ? queueMicrotask
      : function (task) {
          Promise.resolve().then(task);
        };

  // --------------------------------------------------------------- presence

  // Where the other participants are, as each last said and moved since by
  // what the page applied. See `collaborative-editing.md`.
  var peers = new Map();
  var following = null;
  var presenceFrame = 0;
  var drawFrame = 0;

  // as many of the session's last transactions as a late presence update
  // may have to be moved past
  var HISTORY = 200;

  var COLORS = [
    "#d93025",
    "#1a73e8",
    "#188038",
    "#e37400",
    "#9334e6",
    "#007b83",
    "#c5221f",
    "#b06000",
  ];

  /// What a host is told of the local selection: at most once a frame, only
  /// when it changed, and only while every transaction is answered, so that
  /// it is taken at the revision it names.
  function sendPresence() {
    presenceFrame = 0;
    if (
      connection === null ||
      unanswered().length > 0 ||
      connection.outgoing !== null
    ) {
      return;
    }
    // an editor that cannot say where its selection is says nothing
    var tells = editors.filter(function (editor) {
      return typeof editor.presence === "function";
    });
    if (tells.length === 0) {
      return;
    }
    var selection = null;
    for (var i = tells.length - 1; i >= 0 && selection === null; --i) {
      selection = tells[i].presence();
    }
    var key = JSON.stringify(selection);
    if (key === connection.presence) {
      return;
    }
    connection.presence = key;
    connection.submit({
      type: "presence",
      client: connection.client,
      seq: ++connection.presenceSeq,
      base: connection.revision,
      selection: selection,
    });
  }

  function schedulePresence() {
    if (connection !== null && presenceFrame === 0) {
      presenceFrame = requestAnimationFrame(sendPresence);
    }
  }

  /// The editor that shows a selection on the page, null for none.
  function resolver() {
    for (var i = editors.length - 1; i >= 0; --i) {
      if (typeof editors[i].resolveSelection === "function") {
        return editors[i];
      }
    }
    return null;
  }

  /// Hands every peer to `odr.highlight`, which asks the editor each time it
  /// draws where the selection shows: `{ranges, caret, boxes}`.
  function drawPeers() {
    drawFrame = 0;
    var editor = resolver();
    if (odr.highlight === undefined || editor === null) {
      return;
    }
    var keys = {};
    peers.forEach(function (peer) {
      var key = "peer-" + String(peer.client).replace(/[^0-9A-Za-z_-]/g, "_");
      keys[key] = true;
      odr.highlight.set(key, {
        color: peer.color,
        label: peer.name,
        where: JSON.stringify(peer.selection),
        resolve: function () {
          return peer.selection === null
            ? null
            : editor.resolveSelection(peer.selection);
        },
        reveal: function () {
          reveal(editor, peer);
        },
      });
    });
    odr.highlight.keys().forEach(function (key) {
      if (/^peer-/.test(key) && !keys[key]) {
        odr.highlight.remove(key);
      }
    });
    if (following !== null && peers.has(following)) {
      reveal(editor, peers.get(following));
    }
  }

  /// Brings @p peer's selection into view: its page turned to and its chunk
  /// laid out first, where it is in one the page has not.
  function reveal(editor, peer) {
    var shown =
      peer.selection === null ? null : editor.resolveSelection(peer.selection);
    if (!shown) {
      return;
    }
    if (shown.target && odr.chunks !== undefined) {
      odr.chunks.show(shown.target);
      shown = editor.resolveSelection(peer.selection);
    }
    var box = (shown.boxes || [])[0];
    var node = shown.caret
      ? shown.caret.startContainer
      : box && box.nodeType === 1
        ? box
        : shown.target;
    if (node) {
      (node.nodeType === 1 ? node : node.parentElement).scrollIntoView({
        block: "nearest",
        inline: "nearest",
      });
    }
  }

  function schedulePeers() {
    if (drawFrame === 0) {
      drawFrame = requestAnimationFrame(drawPeers);
    }
  }

  /// @p selection moved past @p ops; null where an op took what it names, or
  /// where the page has no transform and @p ops are not empty.
  function moved(selection, ops) {
    if (selection === null || ops.length === 0) {
      return selection;
    }
    if (connection.movePosition === null) {
      return null;
    }
    // a frame and a slide stay until an op takes them
    var holders = [selection.frame, selection.slide].filter(function (id) {
      return id !== undefined;
    });
    for (var h = 0; h < holders.length; ++h) {
      if (
        connection.movePosition(
          { element: holders[h], offset: 0 },
          ops,
          false,
        ) === null
      ) {
        return null;
      }
    }
    if (selection.ranges === undefined) {
      return selection;
    }
    var sheet = selection.sheet;
    var ranges = [];
    for (var i = 0; i < selection.ranges.length; ++i) {
      var range = selection.ranges[i];
      if (sheet !== undefined) {
        // a cell moves with its rows, columns and sheet
        var from = connection.movePosition(
          Object.assign({ sheet: selection.sheet }, range.anchor),
          ops,
          false,
        );
        var to = connection.movePosition(
          Object.assign({ sheet: selection.sheet }, range.focus),
          ops,
          false,
        );
        if (from === null || to === null) {
          return null;
        }
        sheet = from.sheet;
        ranges.push({
          anchor: { column: from.column, row: from.row },
          focus: { column: to.column, row: to.row },
        });
        continue;
      }
      var collapsed =
        JSON.stringify(range.anchor) === JSON.stringify(range.focus);
      // an edge does not grow: text typed at the start lands before it
      var anchorFirst =
        range.anchor.element === range.focus.element
          ? range.anchor.offset <= range.focus.offset
          : ask("precedes", [range.anchor, range.focus]);
      var anchor = connection.movePosition(
        range.anchor,
        ops,
        !collapsed && anchorFirst,
      );
      var focus = connection.movePosition(
        range.focus,
        ops,
        !collapsed && !anchorFirst,
      );
      if (anchor === null || focus === null) {
        return null;
      }
      ranges.push({ anchor: anchor, focus: focus });
    }
    var result = Object.assign({}, selection, { ranges: ranges });
    if (sheet !== undefined) {
      result.sheet = sheet;
    }
    return result;
  }

  /// Every peer's selection moved past @p ops, which the page just applied.
  function movePeers(ops) {
    peers.forEach(function (peer) {
      peer.selection = moved(peer.selection, ops);
    });
    if (peers.size > 0) {
      schedulePeers();
    }
  }

  /// Where @p ops leave their author's caret, null where they say nothing of
  /// it.
  function caretAfter(ops) {
    var op = ops[ops.length - 1];
    var offset;
    switch (op.op) {
      case "insertText":
        offset = op.offset + op.text.length;
        break;
      case "deleteText":
        offset = op.offset;
        break;
      case "insertRun":
        offset = op.text.length;
        break;
      case "splitParagraph":
      case "insertParagraph":
        offset = 0;
        break;
      default:
        return null;
    }
    // a plain file's ops name no element
    var at =
      op.id === undefined
        ? { offset: offset }
        : { element: op.id, offset: offset };
    return { ranges: [{ anchor: at, focus: at }] };
  }

  /// The ops the page applied after revision @p base, in order: what the
  /// session ordered since, then what it has not answered. Null where the
  /// page no longer knows.
  function appliedSince(base) {
    var history = connection.history;
    if (base < connection.historyFrom) {
      return null;
    }
    var ops = [];
    for (var i = 0; i < history.length; ++i) {
      if (history[i].revision > base) {
        ops = ops.concat(history[i].ops);
      }
    }
    unanswered().forEach(function (transaction) {
      ops = ops.concat(transaction.ops);
    });
    if (connection.outgoing !== null) {
      ops = ops.concat(connection.outgoing.ops);
    }
    return ops;
  }

  function remember(revision, ops) {
    connection.history.push({ revision: revision, ops: ops });
    if (connection.history.length > HISTORY) {
      connection.historyFrom = connection.history.shift().revision;
    }
  }

  function takePresence(message) {
    if (message.client === connection.client) {
      return true;
    }
    var pending = connection.ahead.get(message.client);
    if (
      message.seq <= connection.presenceSeen.get(message.client) ||
      (pending !== undefined && message.seq <= pending.seq)
    ) {
      return true;
    }
    var peer = peers.get(message.client);
    if (message.selection === null) {
      // an update that waited for a revision must not bring it back
      connection.presenceSeen.set(
        message.client,
        message.seq === undefined
          ? Math.max(
              connection.presenceSeen.get(message.client) || 0,
              pending === undefined ? 0 : pending.seq,
            )
          : message.seq,
      );
      connection.ahead.delete(message.client);
      if (peers.delete(message.client)) {
        schedulePeers();
      }
      return true;
    }
    if (peer !== undefined && message.base < peer.movedAt) {
      return true;
    }
    if (message.base > connection.revision) {
      // it overtook a transaction it was taken after
      connection.ahead.set(message.client, message);
      return true;
    }
    var since = appliedSince(message.base);
    if (peer === undefined) {
      peer = { client: message.client, movedAt: -1 };
      peers.set(message.client, peer);
    }
    connection.presenceSeen.set(message.client, message.seq);
    connection.ahead.delete(message.client);
    peer.name = typeof message.name === "string" ? message.name : "";
    // the color goes into a stylesheet
    peer.color =
      typeof message.color === "string" && CSS.supports("color", message.color)
        ? message.color
        : COLORS[Math.abs(message.client) % COLORS.length];
    peer.selection = since === null ? null : moved(message.selection, since);
    schedulePeers();
    return true;
  }

  /// Takes the presence updates that waited for the revision they name.
  function takeAhead() {
    connection.ahead.forEach(function (message, client) {
      if (message.base <= connection.revision) {
        connection.ahead.delete(client);
        takePresence(message);
      }
    });
  }

  document.addEventListener("selectionchange", schedulePresence);

  /// What every editor would hand a save, in the order they attached.
  function operations() {
    var ops = [];
    for (var i = 0; i < editors.length; ++i) {
      var mine = editors[i].operations();
      for (var j = 0; j < mine.length; ++j) {
        ops.push(mine[j]);
      }
    }
    return ops;
  }

  /// Hands @p name to the last editor that has it, refusing where none does.
  function delegate(name, argument) {
    for (var i = editors.length - 1; i >= 0; --i) {
      if (typeof editors[i][name] === "function") {
        return editors[i][name](argument) === true;
      }
    }
    odr.editing.refuse("unsupportedEdit", null);
    return false;
  }

  function modeChange(reason) {
    var refused = reason ? refusal(reason) : null;
    fire("onEditModeChange", {
      editing: editing,
      editable: editable,
      reason: reason || null,
      code: refused ? refused.code : 0,
      message: refused ? refused.message : "",
    });
  }

  // --------------------------------------------------------------- drawing

  // The pen and the eraser, for the editor whose `strokes` says where lines go
  // (`docs/design/object-editing.md` decision 6):
  // - `offered()`: whether this page has a use for the tools
  // - `ready(detail)`: whether one can be armed now, refusing where not
  // - `layerAt(event)`: the element a press at @p event draws in, or the one
  //   whose lines the eraser takes; null where the page keeps the press
  // - `insert(layer, stroke)` and `erase(frames)`: one undo step each

  // "pen", "eraser" or null, and what the pen draws with
  var tool = null;
  var pen = { color: "#1a73e8", width: "2pt" };
  /// How far from the pointer the eraser reaches, in pixels on the screen.
  var ERASER_REACH = 8;
  // the pointer drawing or erasing:
  // `{pointer, layer, points, color, width, frame, path}` or
  // `{pointer, layer, at, lines, taken}`
  var drawing = null;

  function strokes() {
    for (var i = editors.length - 1; i >= 0; --i) {
      if (editors[i].strokes !== undefined) {
        return editors[i].strokes;
      }
    }
    return null;
  }

  var SVG = "http://www.w3.org/2000/svg";

  /// The frame the renderer draws around @p stroke, `{points, color, width}`:
  /// `points` is `[x0, y0, x1, y1, ...]` in points from its layer's corner.
  function strokeFrame(stroke) {
    var xs = stroke.points.filter(function (value, i) {
      return i % 2 === 0;
    });
    var ys = stroke.points.filter(function (value, i) {
      return i % 2 === 1;
    });
    var least = function (values) {
      return values.reduce(function (a, b) {
        return Math.min(a, b);
      });
    };
    var most = function (values) {
      return values.reduce(function (a, b) {
        return Math.max(a, b);
      });
    };
    var left = least(xs);
    var top = least(ys);
    // a smaller box is laid out as empty, and draws nothing
    var width = Math.max(most(xs) - left, 0.1);
    var height = Math.max(most(ys) - top, 0.1);
    var frame = document.createElement("div");
    frame.className = "odr-stroke";
    frame.setAttribute(
      "style",
      "position:absolute;left:" +
        left +
        "pt;top:" +
        top +
        "pt;width:" +
        width +
        "pt;height:" +
        height +
        "pt;stroke:" +
        stroke.color +
        ";stroke-width:" +
        stroke.width +
        ";stroke-linecap:round;stroke-linejoin:round;",
    );
    var svg = frame.appendChild(document.createElementNS(SVG, "svg"));
    svg.setAttribute("overflow", "visible");
    svg.setAttribute("preserveAspectRatio", "none");
    svg.setAttribute("viewBox", left + " " + top + " " + width + " " + height);
    svg.setAttribute(
      "style",
      "position:absolute;top:0;left:0;width:100%;height:100%;",
    );
    var path = svg.appendChild(document.createElementNS(SVG, "path"));
    path.setAttribute("d", strokePath(stroke.points));
    path.setAttribute("fill", "none");
    path.setAttribute("vector-effect", "non-scaling-stroke");
    return frame;
  }

  /// The svg path through @p points; one alone is repeated, and draws a dot.
  function strokePath(points) {
    var data = "M" + points[0] + " " + points[1];
    for (var i = 2; i < points.length; i += 2) {
      data += "L" + points[i] + " " + points[i + 1];
    }
    return points.length > 2 ? data : data + "L" + points[0] + " " + points[1];
  }

  function setTool(next) {
    if ([null, "pen", "eraser"].indexOf(next) === -1) {
      throw new Error("odr.editing: no tool " + next);
    }
    if (next !== null) {
      if (strokes() === null) {
        odr.editing.refuse("unsupportedEdit", { tool: next });
        return false;
      }
      if (!strokes().ready({ tool: next })) {
        return false;
      }
      window.getSelection().removeAllRanges();
    }
    dropDrawing();
    tool = next;
    document.documentElement.classList.toggle("odr-drawing", tool !== null);
    return true;
  }

  /// Ends the line or the pass under way as if it had not begun.
  function dropDrawing() {
    if (drawing === null) {
      return;
    }
    if (drawing.points === undefined) {
      drawing.taken.forEach(function (frame) {
        frame.style.visibility = "";
      });
    } else {
      drawing.frame.remove();
    }
    drawing = null;
  }

  /// Where @p event is on @p layer, in points from its corner.
  function layerPoint(layer, event) {
    var rect = layer.getBoundingClientRect();
    var zoom = rect.width / layer.offsetWidth || 1;
    return [
      (event.clientX - rect.left) / zoom - layer.clientLeft,
      (event.clientY - rect.top) / zoom - layer.clientTop,
    ].map(function (value) {
      return Math.round(value * 75) / 100;
    });
  }

  /// The strokes in @p layer, each `{frame, points}`, its points on the screen
  /// no further apart than the eraser reaches.
  function linesIn(layer) {
    return Array.prototype.map.call(
      layer.querySelectorAll(
        ".odr-stroke[data-odr-id], .odr-stroke[data-odr-source-id]",
      ),
      function (frame) {
        var path = frame.querySelector("path, line");
        var matrix = path.getScreenCTM();
        var length = path.getTotalLength();
        var scale = Math.max(
          Math.hypot(matrix.a, matrix.b),
          Math.hypot(matrix.c, matrix.d),
        );
        var steps = Math.min(Math.ceil((length * scale) / ERASER_REACH), 10000);
        var points = [];
        for (var i = 0; i <= steps; ++i) {
          points.push(
            path
              .getPointAtLength(steps === 0 ? 0 : (length * i) / steps)
              .matrixTransform(matrix),
          );
        }
        return { frame: frame, points: points };
      },
    );
  }

  /// Hides every stroke between the eraser's last place and @p event; the
  /// release takes them.
  function eraseTo(event) {
    var from = drawing.at;
    var to = { x: event.clientX, y: event.clientY };
    var dx = to.x - from.x;
    var dy = to.y - from.y;
    var square = dx * dx + dy * dy;
    drawing.at = to;
    drawing.lines = drawing.lines.filter(function (line) {
      var touched = line.points.some(function (point) {
        var along =
          square === 0
            ? 0
            : ((point.x - from.x) * dx + (point.y - from.y) * dy) / square;
        along = Math.min(Math.max(along, 0), 1);
        return (
          Math.hypot(
            point.x - from.x - along * dx,
            point.y - from.y - along * dy,
          ) <= ERASER_REACH
        );
      });
      if (touched) {
        line.frame.style.visibility = "hidden";
        drawing.taken.push(line.frame);
      }
      return !touched;
    });
  }

  function drawTo(event) {
    var samples =
      typeof event.getCoalescedEvents === "function"
        ? event.getCoalescedEvents()
        : [];
    (samples.length === 0 ? [event] : samples).forEach(function (sample) {
      var point = layerPoint(drawing.layer, sample);
      var last = drawing.points.slice(-2);
      // a pointer jitters while nearly still
      if (Math.abs(point[0] - last[0]) + Math.abs(point[1] - last[1]) >= 0.5) {
        drawing.points.push(point[0], point[1]);
      }
    });
    drawing.path.setAttribute("d", strokePath(drawing.points));
  }

  function moveTo(event) {
    if (drawing.points === undefined) {
      eraseTo(event);
    } else {
      drawTo(event);
    }
  }

  /// The layer a press at @p event draws in, null where the page keeps it.
  function pressedLayer(event) {
    return tool !== null && event.target instanceof Element
      ? strokes().layerAt(event)
      : null;
  }

  // ahead of the listeners that place a caret, pin a cell or drag a frame
  document.addEventListener(
    "pointerdown",
    function (event) {
      var layer = pressedLayer(event);
      if (layer === null) {
        return;
      }
      event.preventDefault();
      event.stopPropagation();
      if (event.button !== 0 || drawing !== null) {
        return;
      }
      try {
        layer.setPointerCapture(event.pointerId);
      } catch (error) {
        // a pointer the browser did not report, as a script dispatches one
      }
      if (tool === "eraser") {
        drawing = {
          pointer: event.pointerId,
          layer: layer,
          at: { x: event.clientX, y: event.clientY },
          lines: linesIn(layer),
          taken: [],
        };
        eraseTo(event);
        return;
      }
      var points = layerPoint(layer, event);
      var frame = strokeFrame({
        points: points,
        color: pen.color,
        width: pen.width,
      });
      layer.appendChild(frame);
      drawing = {
        pointer: event.pointerId,
        layer: layer,
        points: points,
        color: pen.color,
        width: pen.width,
        frame: frame,
        path: frame.querySelector("path"),
      };
    },
    true,
  );
  // the press would else place a caret, open a cell or follow a link
  ["mousedown", "click", "dblclick"].forEach(function (type) {
    document.addEventListener(
      type,
      function (event) {
        if (pressedLayer(event) !== null) {
          event.preventDefault();
          event.stopPropagation();
        }
      },
      true,
    );
  });
  document.addEventListener("pointermove", function (event) {
    if (drawing !== null && event.pointerId === drawing.pointer) {
      moveTo(event);
    }
  });
  document.addEventListener("pointerup", function (event) {
    if (drawing === null || event.pointerId !== drawing.pointer) {
      return;
    }
    moveTo(event);
    var ended = drawing;
    dropDrawing();
    if (ended.points !== undefined) {
      strokes().insert(ended.layer, {
        points: ended.points,
        color: ended.color,
        width: ended.width,
      });
      return;
    }
    // another participant may have taken one meanwhile
    var taken = ended.taken.filter(function (frame) {
      return frame.isConnected;
    });
    if (taken.length > 0) {
      strokes().erase(taken);
    }
  });
  document.addEventListener("pointercancel", function (event) {
    if (drawing !== null && event.pointerId === drawing.pointer) {
      dropDrawing();
    }
  });

  odr.editing = {
    sentLog: sentLog,
    inverseOf: inverseOf,
    /// The text an input event puts in. In an editable element WebKit hands a
    /// picked suggestion or autocorrection over in `dataTransfer`, with
    /// `data` null.
    insertedText: function (event) {
      if (event.data !== null) {
        return event.data;
      }
      return event.dataTransfer ? event.dataTransfer.getData("text/plain") : "";
    },
    /// The css colour that shows @p node's text at automatic, as the next
    /// render will (`data-odr-automatic-color`).
    automaticColor: function (node) {
      var rule = body.getAttribute("data-odr-automatic-color");
      return rule === "none" || (rule === "link" && node.closest("a") !== null)
        ? "inherit"
        : "var(--odr-auto-color,initial)";
    },
    /// What turns @p before into @p after: `inserted` takes the place of
    /// `deleted` at `offset`, in UTF-16 code units.
    textDifference: function (before, after) {
      var start = 0;
      var limit = Math.min(before.length, after.length);
      while (start < limit && before[start] === after[start]) {
        ++start;
      }
      var end = 0;
      while (
        end < limit - start &&
        before[before.length - 1 - end] === after[after.length - 1 - end]
      ) {
        ++end;
      }
      // core refuses an offset inside a surrogate pair
      if (start > 0 && /[\uDC00-\uDFFF]/.test(before[start])) {
        --start;
      }
      if (end > 0 && /[\uD800-\uDBFF]/.test(before[before.length - end - 1])) {
        --end;
      }
      return {
        offset: start,
        deleted: before.slice(start, before.length - end),
        inserted: after.slice(start, after.length - end),
      };
    },
    /// Adjacent code-point boundary for a fallback delete, in UTF-16 offsets.
    characterOffset: function (text, offset, direction) {
      var next = Math.max(0, Math.min(text.length, offset + direction));
      var before = text.charCodeAt(next - 1);
      var after = text.charCodeAt(next);
      if (
        before >= 0xd800 &&
        before <= 0xdbff &&
        after >= 0xdc00 &&
        after <= 0xdfff
      ) {
        next += direction;
      }
      return next;
    },
    /// False where nothing on this page can be edited, with the reason on
    /// `onEditModeChange` - so a host can grey its button before a click.
    enable: function () {
      if (!editable) {
        modeChange("readOnly");
        return false;
      }
      if (!editing) {
        editing = true;
        body.classList.add("odr-editing");
        tell("enable");
        modeChange(null);
      }
      return true;
    },
    disable: function () {
      if (editing) {
        // while an editor still takes what is open
        tell("finish");
        editing = false;
        setTool(null);
        tell("disable");
        body.classList.remove("odr-editing");
        modeChange(null);
      }
    },
    isEnabled: function () {
      return editing;
    },
    /// Whether `enable` would succeed.
    isEditable: function () {
      return editable;
    },
    /// What an empty frame on a slide or drawing page shows while editing,
    /// "Add text" until `HtmlConfig` or a host says otherwise; an empty string
    /// shows nothing.
    setFramePrompt: function (text) {
      body.style.setProperty(
        "--odr-frame-prompt",
        JSON.stringify(String(text)),
      );
    },
    /// `paragraph` or `document`, as `<body>` states it. Read per edit, so a
    /// host can widen it without a render.
    scope: function () {
      return body.getAttribute("data-odr-editing-scope") === "paragraph"
        ? "paragraph"
        : "document";
    },

    /// Registers an editor; only `operations` is required. Its `supports` says
    /// which of its gestures this page has no use for.
    attach: function (editor) {
      editors.push(editor);
      if (editing && typeof editor.enable === "function") {
        editor.enable();
      }
    },

    /// The text, highlight and fill colours the document states, as `#rrggbb`,
    /// also where the page shows others in dark mode.
    documentColors: function () {
      var colors = new Set();
      function read(style) {
        [style.color, style.backgroundColor, style.fill].forEach(
          function (value) {
            var rgb = /^rgb\((\d+), (\d+), (\d+)\)$/.exec(value);
            if (rgb !== null) {
              colors.add(
                "#" +
                  rgb
                    .slice(1)
                    .map(function (part) {
                      return ("0" + Number(part).toString(16)).slice(-2);
                    })
                    .join(""),
              );
            }
          },
        );
      }
      body
        .querySelectorAll("[style]:not(.odr-sheet-editor)")
        .forEach(function (element) {
          read(element.style);
        });
      // a sheet's cell styles, which `StyleRegistry` writes as `.c0.c0.c0`
      document.querySelectorAll("style").forEach(function (element) {
        // old WebViews give some elements no sheet
        if (element.sheet === null) {
          return;
        }
        Array.prototype.forEach.call(element.sheet.cssRules, function (rule) {
          if (/^(\.\w+)\1\1$/.test(rule.selectorText || "")) {
            read(rule.style);
          }
        });
      });
      return Array.from(colors);
    },

    /// Whether this page takes @p gesture, the name of a call below, such as
    /// `"format"` or `"insertTextBox"`. What is selected can still refuse it.
    supports: function (gesture) {
      if (!editable) {
        return false;
      }
      if (gesture === "setTool") {
        return strokes() !== null && strokes().offered();
      }
      for (var i = editors.length - 1; i >= 0; --i) {
        if (typeof editors[i][gesture] === "function") {
          return !editors[i].supports || editors[i].supports(gesture);
        }
      }
      return false;
    },

    /// The keys `format` takes here; empty where none.
    formats: function () {
      if (editable) {
        for (var i = editors.length - 1; i >= 0; --i) {
          if (typeof editors[i].formats === "function") {
            return editors[i].formats();
          }
        }
      }
      return [];
    },

    /// Formats the selection in a `FormatStyle` of `page-api.d.ts`; false if
    /// refused.
    format: function (style) {
      return delegate("format", style);
    },

    /// Moves the selected paragraphs half an inch in, or `out`; items of a
    /// list a level. False where refused.
    shiftIndent: function (out) {
      return delegate("shiftIndent", out === true);
    },

    /// Flips a `ToggleProperty` on the selection; a mixed one turns on. On a
    /// collapsed caret at a word boundary the mark waits for the next typed
    /// text, and `onSelectionChange` shows it meanwhile.
    toggle: function (property) {
      return delegate("toggle", property);
    },

    /// Inserts as many rows as the selection spans, `"above"` it (the
    /// default) or `"below"` it. False where refused.
    insertRows: function (where) {
      return delegate("insertRows", where);
    },

    /// The names of the layouts `insertSlide` counts; empty where none.
    slideLayouts: function () {
      return Array.prototype.map.call(
        document.querySelectorAll("template.odr-slide-template"),
        function (template) {
          return template.getAttribute("data-odr-name");
        },
      );
    },

    /// Inserts a slide of the `layout`-th layout (0) at `index`, else after
    /// the selected slide, else last. False where refused.
    insertSlide: function (request) {
      return delegate("insertSlide", request || {});
    },

    /// Inserts a text box on the `page`-th page, else the selected one, else
    /// the current one; `x`, `y`, `width`, `height` in cm, mm, in, pt, pc or
    /// px, or none of them for the middle of the page. False where refused.
    insertTextBox: function (request) {
      return delegate("insertTextBox", request || {});
    },

    /// Inserts a picture: `data` base64 of at most 10 MiB, `type`
    /// `image/png`, `image/jpeg` or `image/gif`, `width` and `height` as
    /// `insertTextBox` takes them. On a slide or drawing page it goes on the
    /// `page`-th page, else the selected one, at `x` and `y`, else in the
    /// middle; in text, at the caret. False where refused.
    insertImage: function (request) {
      return delegate("insertImage", request || {});
    },

    /// Arms "pen", which draws on the pages, or "eraser", which takes each
    /// drawn line it touches whole, the file's too; null for neither. A line,
    /// and what one pass erases, is one undo step. False where refused, as for
    /// a document without pages.
    setTool: function (next) {
      return setTool(next === undefined ? null : next);
    },
    getTool: function () {
      return tool;
    },
    /// What the pen draws with: `color` as `#rrggbb` (`#1a73e8`) and `width`,
    /// a CSS length in a fixed unit (`2pt`); one left out stays. False, and
    /// nothing changed, where it is neither.
    setPen: function (style) {
      var next = Object.assign({}, pen, style);
      if (
        !/^#[0-9a-f]{6}$/i.test(next.color) ||
        !/^(\d+(\.\d+)?|\.\d+)(cm|mm|in|pt|pc|px)$/.test(next.width) ||
        !(parseFloat(next.width) > 0)
      ) {
        return false;
      }
      pen = { color: next.color, width: next.width };
      return true;
    },
    strokeFrame: strokeFrame,

    /// Inserts a comment holding `text`, one line without tabs, by `author`,
    /// dated now, at the caret of a text page, or after what is selected.
    /// Its text then edits in its popover; the selection or Backspace takes
    /// it away. False where refused.
    insertComment: function (request) {
      return delegate("insertComment", request || {});
    },

    /// Inserts a table of `rows` by `columns` (2 by 2) at the caret in the
    /// body: before the paragraph the caret opens, else splitting it there.
    /// False where refused.
    insertTable: function (request) {
      return delegate("insertTable", request || {});
    },

    /// Inserts `count` (1) rows above the caret's cell, below it with
    /// `after`. A merge the new rows fall into grows over them. False where
    /// refused.
    insertTableRow: function (request) {
      return delegate("insertTableRow", request || {});
    },

    /// Removes the rows the caret's cell spans; refused where a merge starts
    /// in them and reaches past, or they are all the table has. A delete
    /// cannot be taken back once the page is connected.
    removeTableRow: function () {
      return delegate("removeTableRow");
    },

    /// `insertTableRow` for columns, left of the caret's cell or right of it
    /// with `after`.
    insertTableColumn: function (request) {
      return delegate("insertTableColumn", request || {});
    },

    /// `removeTableRow` for columns.
    removeTableColumn: function () {
      return delegate("removeTableColumn");
    },

    /// Removes the `page`-th slide, else the selected one, else the current
    /// one. False where refused.
    removeSlide: function (request) {
      return delegate("removeSlide", request || {});
    },

    /// Puts the `page`-th slide, else the selected one, else the current one,
    /// at `index` among the slides, counted after the move, or `by` places
    /// from where it is, negative towards the first. False where refused.
    moveSlide: function (request) {
      return delegate("moveSlide", request || {});
    },

    /// The index of the slide that `removeSlide`, `moveSlide` and
    /// `insertSlide` take without one: the selected one while any of it is in
    /// the viewport, else the current one. Null where there is none.
    currentSlide: function () {
      for (var i = editors.length - 1; i >= 0; --i) {
        if (typeof editors[i].currentSlide === "function") {
          return editors[i].currentSlide();
        }
      }
      return null;
    },

    /// Removes the table the caret is in, with the frame it is all of. False
    /// where refused.
    removeTable: function () {
      return delegate("removeTable", {});
    },

    /// The names of the workbook's sheets, in order; empty where the page does
    /// not hold them all.
    sheetNames: function () {
      return document.querySelector("template.odr-sheet-template") === null
        ? []
        : Array.prototype.map.call(
            document.querySelectorAll(".odr-sheet"),
            function (sheet) {
              return sheet.getAttribute("data-odr-sheet-name");
            },
          );
    },

    /// Inserts an empty sheet at `index`, else after the one shown, named
    /// `name`, else by its number. False where refused.
    insertSheet: function (request) {
      return delegate("insertSheet", request || {});
    },

    /// Removes the `sheet`-th sheet, else the one shown. False where refused.
    removeSheet: function (request) {
      return delegate("removeSheet", request || {});
    },

    /// Puts the `sheet`-th sheet, else the one shown, at `index` among the
    /// sheets, counted after the move. False where refused.
    moveSheet: function (request) {
      return delegate("moveSheet", request || {});
    },

    /// Removes the rows the selection spans. False where refused.
    deleteRows: function () {
      return delegate("deleteRows");
    },

    /// Inserts as many columns as the selection spans, `"left"` of it (the
    /// default) or `"right"` of it. False where refused.
    insertColumns: function (where) {
      return delegate("insertColumns", where);
    },

    /// Removes the columns the selection spans. False where refused.
    deleteColumns: function () {
      return delegate("deleteColumns");
    },

    /// The style the selection shows, a key per property the covered runs
    /// agree on; raised by an editor as the selection moves.
    selectionChanged: function (style) {
      fire("onSelectionChange", style);
    },

    /// Reports a refused edit, dropping a repeat of the same one within two
    /// seconds: four taps on a locked cell are one snackbar. @p detail is how
    /// the format addresses it. Painting it is the editor's.
    refuse: function (reason, detail) {
      var refused = refusal(reason);
      var key = reason + ":" + JSON.stringify(detail || null);
      var now = Date.now();
      if (
        lastRefusal !== null &&
        lastRefusal.key === key &&
        now - lastRefusal.at < 2000
      ) {
        return;
      }
      lastRefusal = { key: key, at: now };
      var event = {
        reason: reason,
        code: refused.code,
        message: refused.message,
      };
      for (var field in detail) {
        if (Object.prototype.hasOwnProperty.call(detail, field)) {
          event[field] = detail[field];
        }
      }
      fire("onEditRefused", event);
    },

    /// The cells the edits so far left computing an old input. Raised
    /// whenever the set changes, which an undo does too.
    stale: function (detail) {
      fire("onCellsStale", detail);
    },

    /// The log a host's save button reads; an editor calls it when its log
    /// moved.
    changed: function () {
      var count = operations().length;
      fire("onEditChange", {
        dirty: count > 0,
        operations: count,
        canUndo: ask("canUndo"),
        canRedo: ask("canRedo"),
      });
    },

    /// The envelope a host hands to `Document::edit` before saving. The
    /// version is what the library takes; a check page asserts it, because
    /// nothing else here would notice the two drifting apart.
    getOperations: function () {
      var ops = operations();
      editors.forEach(function (editor) {
        if (editor.pending !== undefined) {
          ops = ops.concat(editor.pending());
        }
      });
      return JSON.stringify({ version: 3, ops: ops });
    },

    /// False where no editor has an edit to take back.
    undo: function () {
      return ask("undo");
    },
    redo: function () {
      return ask("redo");
    },

    /// The host saved: every editor's log resets and undo starts over.
    committed: function () {
      tell("committed");
      odr.editing.changed();
    },

    /// Streams every local transaction to @p host's `submit` as the page
    /// applies it, instead of only recording it. Without a `submit` it goes
    /// to `odr.onTransaction`, and a presence update to `odr.onPresence`,
    /// which the host bridge carries as `transaction` and `presence`
    /// messages. `client` names this page's created ids,
    /// `revision` is the session's revision the page was rendered at.
    connect: function (host) {
      host = host || {};
      // an editor that streams says so; one that does not would drop every
      // edit, and edits made before connecting never reach the session
      var streams = editors.some(function (editor) {
        return typeof editor.connect === "function";
      });
      if (!streams || operations().length > 0) {
        return false;
      }
      connection = {
        submit:
          typeof host.submit === "function"
            ? host.submit
            : function (message) {
                fire(
                  message.type === "presence" ? "onPresence" : "onTransaction",
                  message,
                );
              },
        client: typeof host.client === "number" ? host.client : 0,
        revision: typeof host.revision === "number" ? host.revision : 0,
        next: 1,
        outgoing: null,
        inFlight: null,
        queue: [],
        // the module's transform once it loaded; a module from before it
        // has none, and the page then cannot keep edits that cross
        transform: null,
        // the transactions in flight the page took back before the session
        // answered them, whose refusals it waits for
        refused: [],
        // the module's `transformPosition` once it loaded
        movePosition: null,
        // what the session ordered, as `{revision, ops}`, complete after
        // `historyFrom`
        history: [],
        historyFrom: typeof host.revision === "number" ? host.revision : 0,
        // what the host was last told, as JSON: a page with no selection
        // says nothing
        presence: "null",
        // from the clock, so a page that reconnects or reloads under its
        // client id goes on past what the others saw of it
        presenceSeq: Date.now(),
        // includes departures, so a delayed update cannot bring a peer back
        presenceSeen: new Map(),
        ahead: new Map(),
      };
      var connected = connection;
      var loading = odr.editing.module();
      if (loading !== null) {
        loading.then(function (instance) {
          if (typeof instance.transform === "function") {
            connected.transform = function (ops, applied, appliedFirst) {
              return instance.transform(
                JSON.stringify(ops),
                JSON.stringify(applied),
                appliedFirst,
              );
            };
          }
          if (typeof instance.transformPosition === "function") {
            connected.movePosition = function (position, ops, movesWithInsert) {
              return instance.transformPosition(
                JSON.stringify(position),
                JSON.stringify(ops),
                movesWithInsert,
              );
            };
          }
        });
      }
      tell("connect", connection.client);
      schedulePresence();
      return true;
    },

    /// Called by an editor whose selection moved where the browser's does
    /// not follow, as a sheet's pin: a host hears of it as of any other.
    selectionMoved: function () {
      schedulePresence();
    },

    /// The other participants a host told of, `{client, name, color,
    /// selection}`, their selections where this page shows them now.
    peers: function () {
      return Array.from(peers.values()).map(function (peer) {
        return {
          client: peer.client,
          name: peer.name,
          color: peer.color,
          selection: peer.selection,
        };
      });
    },

    /// Keeps @p client's selection in view as it moves; null stops.
    follow: function (client) {
      following = client === null || client === undefined ? null : client;
      if (following !== null) {
        schedulePeers();
      }
      return following === null || peers.has(following);
    },

    /// Whether the page computes with its wasm module: false where it carries
    /// none, or where the browser is older than Chrome 74.
    hasModule: runsModule,

    /// The page's wasm module, which holds the formula evaluator and the op
    /// transform: a promise, loaded on first ask, or null where
    /// `hasModule()` is false.
    module: function () {
      if (module === null && runsModule()) {
        module = window.createOdrPage();
      }
      return module;
    },

    /// Goes back to recording only; what is still unanswered stays applied.
    disconnect: function () {
      if (connection !== null) {
        connection = null;
        peers.clear();
        following = null;
        drawPeers();
        tell("disconnect");
      }
    },

    isConnected: function () {
      return connection !== null;
    },

    /// The revision of the session the page last heard of.
    revision: function () {
      return connection === null ? null : connection.revision;
    },

    /// Called by an editor with the ops of a step it applied; answers the id
    /// of the transaction they travel in, null where nothing is connected.
    submit: function (ops) {
      if (connection === null || ops.length === 0) {
        return null;
      }
      if (connection.outgoing === null) {
        connection.outgoing = { id: connection.next++, ops: [] };
        later(flush);
      }
      for (var i = 0; i < ops.length; ++i) {
        connection.outgoing.ops.push(ops[i]);
      }
      movePeers(ops);
      return connection.outgoing.id;
    },

    /// What the host pushes, as an object or its JSON: `ack` of the
    /// transaction in flight with the session's revision, `refuse` of it, or
    /// a `transaction` another participant made. False for one the page
    /// cannot take, which ends the connection.
    receive: function (message) {
      if (typeof message === "string") {
        message = JSON.parse(message);
      }
      if (
        connection === null ||
        message === null ||
        typeof message !== "object"
      ) {
        return false;
      }
      if (message.type === "ack") {
        if (connection.refused.indexOf(message.id) !== -1) {
          // the page and the session disagree on what conflicts
          odr.onError(codes.EditConflict || 0, messages.EditConflict);
          odr.editing.disconnect();
          return false;
        }
        if (
          connection.inFlight === null ||
          message.id !== connection.inFlight.id
        ) {
          return false;
        }
        remember(message.revision, connection.inFlight.ops);
        connection.revision = message.revision;
        connection.inFlight = null;
        tell("acknowledged", message.id);
        send();
        takeAhead();
        schedulePresence();
        return true;
      }
      if (message.type === "refuse") {
        if (connection.refused.indexOf(message.id) !== -1) {
          connection.refused.splice(connection.refused.indexOf(message.id), 1);
          return true;
        }
        if (
          connection.inFlight === null ||
          message.id !== connection.inFlight.id
        ) {
          return false;
        }
        // an open composition is a step too, and goes out before the rest
        tell("settle");
        // transactions sent after it were made on top of it, so they go too
        flush();
        var taken = unanswered().map(function (transaction) {
          return transaction.id;
        });
        connection.inFlight = null;
        connection.queue = [];
        if (!rollback(taken)) {
          return false;
        }
        odr.editing.refuse("unsupportedEdit", {
          transaction: message.id,
          detail: message.reason === undefined ? null : message.reason,
        });
        odr.editing.changed();
        return true;
      }
      if (message.type === "transaction") {
        tell("settle");
        flush();
        var remote = { ops: message.ops, conflict: -1 };
        if (unanswered().length > 0) {
          if (connection.transform === null) {
            // the session ordered it before what this page has unanswered,
            // and the page has no transform: the host renders it again
            odr.onError(codes.unnameableEdit || 0, messages.unnameableEdit);
            odr.editing.disconnect();
            return false;
          }
          remote = rebase(message.ops);
        }
        if (remote.conflict !== -1) {
          var pending = unanswered();
          var dropped = pending.slice(remote.conflict);
          if (dropped[0] === connection.inFlight) {
            connection.refused.push(connection.inFlight.id);
            connection.inFlight = null;
          }
          connection.queue = connection.queue.filter(function (transaction) {
            return dropped.indexOf(transaction) === -1;
          });
          var ids = dropped.map(function (transaction) {
            return transaction.id;
          });
          if (!rollback(ids)) {
            return false;
          }
          odr.editing.refuse("EditConflict", {
            transaction: ids[0],
            detail: remote.reason,
          });
        }
        if (!ask("applyRemote", remote.ops)) {
          odr.onError(codes.unnameableEdit || 0, messages.unnameableEdit);
          odr.editing.disconnect();
          return false;
        }
        remember(message.revision, message.ops);
        connection.revision = message.revision;
        movePeers(remote.ops);
        var author = peers.get(message.client);
        if (author !== undefined && remote.ops.length > 0) {
          // its caret goes with what it typed, not with its next update
          var caret = caretAfter(remote.ops);
          if (caret !== null) {
            author.selection = caret;
          }
          author.movedAt = message.revision;
        }
        send();
        takeAhead();
        odr.editing.changed();
        return true;
      }
      if (message.type === "presence") {
        return takePresence(message);
      }
      return false;
    },
  };

  if (body.hasAttribute("data-odr-frame-prompt")) {
    odr.editing.setFramePrompt(body.getAttribute("data-odr-frame-prompt"));
  }

  /// The name the apps and the wasm package call. Same envelope.
  odr.generateDiff = function () {
    return odr.editing.getOperations();
  };

  /// The undo chord. A form field keeps its own text undo, and a key no editor
  /// took is left to the browser.
  function chordKey(event) {
    if (!editing || event.altKey || !(event.ctrlKey || event.metaKey)) {
      return;
    }
    var target = event.target;
    if (target && /^(INPUT|TEXTAREA|SELECT)$/.test(target.tagName)) {
      return;
    }
    var chord = event.key.toLowerCase();
    if (chord !== "z" && chord !== "y") {
      return;
    }
    var taken =
      chord === "y" || event.shiftKey ? odr.editing.redo() : odr.editing.undo();
    if (taken) {
      event.stopPropagation();
      event.preventDefault();
    }
  }

  if (odr.takesKeys("shortcuts")) {
    document.addEventListener("keydown", chordKey, true);
  }
})();
