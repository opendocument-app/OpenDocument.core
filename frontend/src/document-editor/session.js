// The log a save reads and undo takes back, and the edits of the other
// participants.
(function () {
  "use strict";

  var odr = window.odr;
  var shared = odr.documentEditor;
  if (shared === undefined) {
    return;
  }

  // of `model.js`
  var withView = shared.withView;
  var logChanged = shared.logChanged;
  var paragraphOf = shared.paragraphOf;
  var refreshLineBox = shared.refreshLineBox;
  var paragraphAfter = shared.paragraphAfter;
  var addressed = shared.addressed;

  // of `lists.js`
  var setParagraphList = shared.setParagraphList;
  var setListLabel = shared.setListLabel;
  var setListStart = shared.setListStart;

  // of `steps.js`
  var merges = shared.merges;
  var continuations = shared.continuations;
  var removed = shared.removed;
  var byId = shared.byId;
  var texts = shared.texts;
  var setRunText = shared.setRunText;
  var insertRun = shared.insertRun;
  var appendRun = shared.appendRun;
  var insertLineBreak = shared.insertLineBreak;
  var insertImage = shared.insertImage;
  var insertAnnotation = shared.insertAnnotation;
  var placeImage = shared.placeImage;
  var insertStroke = shared.insertStroke;
  var removeElement = shared.removeElement;
  var leaving = shared.leaving;
  var putReturning = shared.putReturning;
  var splitParagraph = shared.splitParagraph;
  var unmergeParagraph = shared.unmergeParagraph;
  var mergeParagraph = shared.mergeParagraph;
  var setRunStyle = shared.setRunStyle;
  var setParagraphStyle = shared.setParagraphStyle;
  var insertParagraph = shared.insertParagraph;
  var setFrameBox = shared.setFrameBox;
  var slideInsertion = shared.slideInsertion;
  var slideRemoval = shared.slideRemoval;
  var slideMove = shared.slideMove;
  var textBoxInsertion = shared.textBoxInsertion;

  // of `tables.js`
  var insertTableBefore = shared.insertTableBefore;
  var remoteTableStep = shared.remoteTableStep;

  // -------------------------------------------------------------------- log

  // a step holds the operations it puts on the wire and the two halves of
  // taking it back; `done` is what a save reads, `undone` what redo replays
  var done = [];
  var undone = [];

  // undo and redo take all steps of one gesture together
  shared.gesture = 0;

  function perform(step) {
    if (step === null) {
      return null;
    }
    step.apply();
    return record(step);
  }

  /// Puts @p step on the log without applying it: the page shows it already.
  /// A connected page sends its ops at once.
  function record(step) {
    step.gesture = shared.gesture;
    done.push(step);
    undone.length = 0;
    sent.remember(odr.editing.submit(step.ops), step.ops, function () {
      step.revert();
      done.splice(done.lastIndexOf(step), 1);
    });
    logChanged();
    return step;
  }

  /// The ids of what @p step put in, as the session may restore those; none
  /// without a session.
  function madeBy(step) {
    return !odr.editing.isConnected()
      ? []
      : step.ops
          .map(invertOp)
          .filter(function (op) {
            return op !== null && /^remove(Element|Slide)$/.test(op.op);
          })
          .map(function (op) {
            return op.op === "removeSlide" ? op.page : op.id;
          });
  }

  function takeBack(step) {
    var made = madeBy(step).map(function (id) {
      var element =
        addressed(id) || document.querySelector('[data-odr-page="' + id + '"]');
      if (element !== null) {
        leaving(element);
      }
      return { id: id, element: element };
    });
    step.revert();
    made.forEach(function (each) {
      if (each.element !== null && each.element.parentNode === null) {
        removed.set(String(each.id), each.element);
      }
    });
  }

  function applyAgain(step) {
    step.apply();
    madeBy(step).forEach(function (id) {
      removed.delete(String(id));
    });
  }

  // ------------------------------------------------------------- streaming

  var sent = odr.editing.sentLog(invertOp, applyRemote);

  /// The op that takes @p op back, null for one that has none. See
  /// `docs/design/editing.md`.
  function invertOp(op) {
    switch (op.op) {
      case "setText":
        return { op: "setText", id: op.id, from: op.text, text: op.from };
      case "insertText":
        return {
          op: "deleteText",
          id: op.id,
          offset: op.offset,
          text: op.text,
        };
      case "deleteText":
        return {
          op: "insertText",
          id: op.id,
          offset: op.offset,
          text: op.text,
        };
      case "insertRun":
      case "insertLineBreak":
      case "insertImage":
      case "insertStroke":
      case "insertAnnotation":
      case "insertTable":
      case "insertParagraph":
      case "insertTextBox":
      case "restoreElement":
        return { op: "removeElement", id: op.id };
      case "removeElement":
        return { op: "restoreElement", id: op.id };
      case "insertSlide":
        return { op: "removeSlide", page: op.id };
      case "removeSlide":
        return { op: "restoreElement", id: op.page };
      case "moveSlide":
        return {
          op: "moveSlide",
          page: op.page,
          from: op.index,
          index: op.from,
        };
      case "splitParagraph": {
        var merge = {
          op: "mergeParagraph",
          paragraph: op.paragraph,
          next: op.id,
        };
        merges.set(merge, op.after === undefined ? null : op.after);
        return merge;
      }
      case "mergeParagraph": {
        var split = {
          op: "splitParagraph",
          paragraph: op.paragraph,
          id: op.next,
        };
        var after = merges.get(op);
        if (after !== undefined && after !== null) {
          split.after = after;
        }
        return split;
      }
      case "setTextStyle":
      case "setParagraphStyle":
        return { op: op.op, id: op.id, from: op.style, style: op.from };
      case "setParagraphList":
        return { op: op.op, id: op.id, from: op.list, list: op.from };
      case "setListStart":
        if (continuations.has(op)) {
          return null;
        }
        return { op: op.op, id: op.id, from: op.start, start: op.from };
      case "setListLabel":
        return { op: op.op, id: op.id, from: op.label, label: op.from };
      case "setFrameBox":
        return { op: op.op, id: op.id, from: op.box, box: op.from };
      case "insertRows":
        return { op: "deleteRows", id: op.id, row: op.row, count: op.count };
      case "insertColumns":
        return {
          op: "deleteColumns",
          id: op.id,
          column: op.column,
          count: op.count,
        };
      default:
        return null;
    }
  }

  /// The step that applies another participant's @p op to this page. Throws
  /// if the page lacks an element the op names.
  function remoteStep(op) {
    switch (op.op) {
      case "setText":
        return setRunText(checkedRun(op.id, 0, op.from, op.from), op.text);
      case "insertText":
      case "deleteText": {
        var at = op.offset;
        var run = checkedRun(
          op.id,
          at,
          op.op === "deleteText" ? op.text : "",
          null,
        );
        var text = run.textContent;
        return setRunText(
          run,
          op.op === "insertText"
            ? text.slice(0, at) + op.text + text.slice(at)
            : text.slice(0, at) + text.slice(at + op.text.length),
        );
      }
      case "insertRun":
        if (op.parent !== undefined) {
          return appendRun(byId(op.parent), op.text, op.id);
        }
        return op.after !== undefined
          ? insertRun(byId(op.after), "after", op.text, op.id)
          : insertRun(byId(op.before), "before", op.text, op.id);
      case "insertLineBreak":
        if (op.parent !== undefined) {
          return insertLineBreak(byId(op.parent), "parent", op.id);
        }
        return op.after !== undefined
          ? insertLineBreak(byId(op.after), "after", op.id)
          : insertLineBreak(byId(op.before), "before", op.id);
      case "insertTable":
        return insertTableBefore(
          byId(op.before),
          op.rows,
          op.columns,
          op.id,
          op.paragraphs,
        );
      case "insertRows":
      case "insertColumns":
      case "deleteRows":
      case "deleteColumns":
        return remoteTableStep(op);
      case "insertStroke":
        return insertStroke(
          op.page === undefined ? byId(op.paragraph) : pageById(op.page),
          op,
          op.id,
        );
      case "insertImage":
        if (op.page !== undefined) {
          return placeImage(pageById(op.page), op, op.id);
        }
        if (op.parent !== undefined) {
          return insertImage(byId(op.parent), "parent", op, op.id);
        }
        return op.after !== undefined
          ? insertImage(byId(op.after), "after", op, op.id)
          : insertImage(byId(op.before), "before", op, op.id);
      case "insertAnnotation":
        if (op.parent !== undefined) {
          return insertAnnotation(byId(op.parent), "parent", op, op.id);
        }
        return op.after !== undefined
          ? insertAnnotation(byId(op.after), "after", op, op.id)
          : insertAnnotation(byId(op.before), "before", op, op.id);
      case "removeElement":
        return removeElement(attached(byId(op.id)));
      case "restoreElement":
        return restoreStep(op.id);
      case "insertParagraph":
        return insertParagraph(byId(op.after), op.id);
      case "splitParagraph": {
        var paragraph = byId(op.paragraph);
        var after = op.after === undefined ? null : byId(op.after);
        var back = removed.get(String(op.id));
        return back === undefined
          ? splitParagraph(paragraph, after, op.id)
          : unmergeParagraph(paragraph, after, back);
      }
      case "mergeParagraph": {
        var merged = byId(op.paragraph);
        var next = byId(op.next);
        if (paragraphAfter(merged) !== next) {
          throw new Error("element " + op.next + " does not follow");
        }
        return mergeParagraph(merged);
      }
      case "insertSlide":
        return slideInsertion(op.index, op.layout, op);
      case "removeSlide":
        return slideRemoval(attached(pageById(op.page)));
      case "moveSlide":
        return slideMove(attached(pageById(op.page)), op.index);
      case "insertTextBox":
        return textBoxInsertion(pageById(op.page), op, op);
      case "setTextStyle":
        return setRunStyle(byId(op.id), op.style);
      case "setParagraphStyle":
        return setParagraphStyle(byId(op.id), op.style);
      case "setFrameBox":
        return setFrameBox(byId(op.id), op.box);
      case "setParagraphList": {
        var listing = setParagraphList(byId(op.id), op.list);
        if (listing === null) {
          throw new Error("paragraph " + op.id + " cannot take that list");
        }
        return listing;
      }
      case "setListStart": {
        var restart = setListStart(byId(op.id), op.start);
        if (restart === null) {
          throw new Error("paragraph " + op.id + " cannot restart");
        }
        return restart;
      }
      case "setListLabel": {
        var relabel = setListLabel(byId(op.id), op.label);
        if (relabel === null) {
          throw new Error("paragraph " + op.id + " cannot take that label");
        }
        return relabel;
      }
      default:
        throw new Error("no view of " + op.op);
    }
  }

  /// The run @p id, checked to hold @p expected at @p offset, and to be
  /// exactly @p whole unless that is null. A page that differs from the
  /// session must not apply an edit made on text it does not show.
  function checkedRun(id, offset, expected, whole) {
    var run = byId(id);
    var text = run.textContent;
    if (
      (whole !== null && text !== whole) ||
      offset > text.length ||
      text.slice(offset, offset + expected.length) !== expected
    ) {
      throw new Error("run " + id + " does not hold what the op replaces");
    }
    return run;
  }

  /// The slide or drawing page of id @p id.
  function pageById(id) {
    var page =
      document.querySelector('[data-odr-page="' + id + '"]') ||
      removed.get(String(id));
    if (page === undefined || !page.hasAttribute("data-odr-page")) {
      throw new Error("no page " + id);
    }
    return page;
  }

  function attached(element) {
    if (element.parentNode === null) {
      throw new Error("the page took that element away already");
    }
    return element;
  }

  /// Puts back what the page took away, the element @p id names or one that
  /// holds it.
  function restoreStep(id) {
    var key = String(id);
    var element = removed.get(key);
    if (element === undefined) {
      removed.forEach(function (candidate, candidateKey) {
        if (
          element === undefined &&
          candidate.querySelector('[data-odr-id="' + key + '"]') !== null
        ) {
          element = candidate;
          key = candidateKey;
        }
      });
    }
    if (element === undefined) {
      throw new Error("no removed element " + id);
    }
    var styled = element.odrRemovedFrom.styled;
    var paragraph = null;
    return {
      ops: [],
      apply: function () {
        putReturning(element);
        paragraph = element.nodeName === "X-P" ? null : paragraphOf(element);
        if (styled !== null) {
          element.parentNode.insertBefore(styled, element.nextSibling);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
        removed.delete(key);
      },
      revert: function () {
        element.parentNode.removeChild(element);
        if (styled !== null) {
          styled.parentNode.removeChild(styled);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
        removed.set(key, element);
      },
    };
  }

  /// Applies another participant's transaction to the page, whole or not at
  /// all. The page's own undo history ends there.
  function applyRemote(ops) {
    shared.dropPending();
    // its offset may not hold any more
    shared.composedMark = null;
    return withView(function () {
      var applied = [];
      try {
        for (var i = 0; i < ops.length; ++i) {
          var step = remoteStep(ops[i]);
          if (step !== null) {
            step.apply();
            applied.push(step);
          }
        }
      } catch (error) {
        for (var j = applied.length - 1; j >= 0; --j) {
          applied[j].revert();
        }
        return false;
      }
      done.length = 0;
      undone.length = 0;
      shared.markFrames();
      return true;
    });
  }

  /// The ops that take @p steps back, last first; null where one has none.
  function inverseOf(steps) {
    var ops = [];
    for (var i = steps.length - 1; i >= 0; --i) {
      for (var j = steps[i].ops.length - 1; j >= 0; --j) {
        var inverse = invertOp(steps[i].ops[j]);
        if (inverse === null) {
          return null;
        }
        ops.push(inverse);
      }
    }
    return ops;
  }

  /// The ops that do @p steps again after their inverse, which brings back
  /// what they created rather than creating it twice; null where one cannot,
  /// as rows a delete took for good.
  function redoOf(steps) {
    var ops = [];
    for (var i = 0; i < steps.length; ++i) {
      for (var j = 0; j < steps[i].ops.length; ++j) {
        var inverse = invertOp(steps[i].ops[j]);
        var again = inverse === null ? null : invertOp(inverse);
        if (again === null) {
          return null;
        }
        ops.push(again);
      }
    }
    return ops;
  }

  /// A copy of @p op carrying @p text: folding must not write into the
  /// operation its step hands over again after an undo and a redo.
  function withText(op, text) {
    var copy = {};
    for (var field in op) {
      if (Object.prototype.hasOwnProperty.call(op, field)) {
        copy[field] = op[field];
      }
    }
    copy.text = text;
    return copy;
  }

  // the fields an op names an element in
  var NAMING = ["id", "after", "before", "parent", "paragraph", "page"];

  /// The earlier operation of a kind in @p kinds on @p op's run. One of a
  /// kind in @p skips on that run lies between them harmlessly - its text and
  /// its style are independent - but any other operation naming the run
  /// stops the walk: a run put beside it takes what it holds at that moment.
  /// @p naming holds where in @p result an element is named, by its id.
  function foldable(result, naming, op, kinds, skips) {
    var places = naming.get(op.id) || [];
    for (var i = places.length - 1; i >= 0; --i) {
      var earlier = result[places[i]];
      if (earlier.id === op.id && kinds.indexOf(earlier.op) !== -1) {
        return places[i];
      }
      if (earlier.id !== op.id || skips.indexOf(earlier.op) === -1) {
        return -1;
      }
    }
    return -1;
  }

  /// @p over's keys written over @p base's.
  function merged(base, over) {
    var result = {};
    var key;
    for (key in base) {
      if (Object.prototype.hasOwnProperty.call(base, key)) {
        result[key] = base[key];
      }
    }
    for (key in over) {
      if (Object.prototype.hasOwnProperty.call(over, key)) {
        result[key] = over[key];
      }
    }
    return result;
  }

  /// @p earlier with @p later's keys written over it: the first value each
  /// key had, and the last it was given.
  function withStyle(earlier, later) {
    return {
      op: earlier.op,
      id: earlier.id,
      from: merged(later.from, earlier.from),
      style: merged(earlier.style, later.style),
    };
  }

  var TEXT_OPS = ["setText", "insertText", "deleteText"];

  /// The text @p op's run held before it, a fold of earlier ones included.
  function textBefore(op) {
    return op.op === "setText" ? op.from : texts.get(op).before;
  }

  /// Folds what a save need not carry: several edits to one run are one
  /// `setText` from the text it started at to the one it ends at, a run
  /// created and typed into is one insert, and two marks on one run, or two
  /// styles of one paragraph, are one where the later keys win. The result is
  /// still invertible.
  function coalesce(ops) {
    var result = [];
    var naming = new Map();
    for (var i = 0; i < ops.length; ++i) {
      var op = ops[i];
      var at = -1;
      if (TEXT_OPS.indexOf(op.op) !== -1) {
        at = foldable(result, naming, op, ["insertRun"].concat(TEXT_OPS), [
          "setTextStyle",
        ]);
        if (at !== -1) {
          var after = texts.get(op).after;
          var earlier = result[at];
          result[at] =
            earlier.op === "insertRun"
              ? withText(earlier, after)
              : {
                  op: "setText",
                  id: op.id,
                  from: textBefore(earlier),
                  text: after,
                };
          continue;
        }
      }
      if (op.op === "setTextStyle") {
        at = foldable(result, naming, op, ["setTextStyle"], TEXT_OPS);
        if (at !== -1) {
          result[at] = withStyle(result[at], op);
          continue;
        }
      }
      if (op.op === "setParagraphStyle") {
        at = foldable(result, naming, op, ["setParagraphStyle"], []);
        if (at !== -1) {
          result[at] = withStyle(result[at], op);
          continue;
        }
      }
      NAMING.forEach(function (field) {
        if (op[field] === undefined) {
          return;
        }
        var places = naming.get(op[field]) || [];
        if (places[places.length - 1] !== result.length) {
          places.push(result.length);
          naming.set(op[field], places);
        }
      });
      result.push(op);
    }
    return result;
  }

  function operations() {
    var ops = [];
    for (var i = 0; i < done.length; ++i) {
      for (var j = 0; j < done[i].ops.length; ++j) {
        ops.push(done[i].ops[j]);
      }
    }
    return coalesce(ops);
  }

  Object.assign(shared, {
    done: done,
    undone: undone,
    perform: perform,
    record: record,
    takeBack: takeBack,
    applyAgain: applyAgain,
    sent: sent,
    applyRemote: applyRemote,
    inverseOf: inverseOf,
    redoOf: redoOf,
    merged: merged,
    operations: operations,
  });
})();
