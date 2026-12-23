// The cells a formula reads: ranges, how they move with rows and columns, and
// the order to compute in.
(function () {
  "use strict";

  if (document.querySelector(".odr-sheet") === null) {
    return;
  }
  var parts = window.odr.sheetEditor;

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
      (one.row === undefined ||
        other.row === undefined ||
        one.row === other.row)
    );
  }

  /// The name of the sheet in @p other, as the file spells it.
  function statedName(other) {
    return other.getAttribute("data-odr-sheet-name") || "";
  }

  function bound(text) {
    return text === "*" ? Infinity : Number(text);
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
          }),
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

  Object.assign(parts, {
    STYLE_OPS: STYLE_OPS,
    STRUCTURE_OPS: STRUCTURE_OPS,
    overlaps: overlaps,
    statedName: statedName,
    bound: bound,
    arrayOf: arrayOf,
    positionsOf: positionsOf,
    spread: spread,
    readsAny: readsAny,
    movedIndex: movedIndex,
    movedSpan: movedSpan,
    NESTING: NESTING,
    inOrder: inOrder,
    cyclesOf: cyclesOf,
    difference: difference,
  });
})();
