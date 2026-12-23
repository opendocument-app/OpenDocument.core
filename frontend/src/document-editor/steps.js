// The steps an edit is made of. A builder answers `{ops, apply, revert}`: what
// goes on the wire, and the two halves of doing it and taking it back.
(function () {
  "use strict";

  var odr = window.odr;
  var shared = odr.documentEditor;
  if (shared === undefined) {
    return;
  }

  // of `model.js`
  var root = shared.root;
  var viewAdapter = shared.viewAdapter;
  var mint = shared.mint;
  var idOf = shared.idOf;
  var pageIdOf = shared.pageIdOf;
  var MARKER = shared.MARKER;
  var takesNoRoom = shared.takesNoRoom;
  var paragraphOf = shared.paragraphOf;
  var isLineBox = shared.isLineBox;
  var lineBoxOf = shared.lineBoxOf;
  var refreshLineBox = shared.refreshLineBox;
  var shellCopy = shared.shellCopy;
  var isListBox = shared.isListBox;
  var paragraphAfter = shared.paragraphAfter;
  var addressed = shared.addressed;
  var putBack = shared.putBack;
  var hexOf = shared.hexOf;
  var indentOf = shared.indentOf;
  var pixels = shared.pixels;
  var centimetres = shared.centimetres;
  var pages = shared.pages;

  // of `lists.js`
  var renumber = shared.renumber;
  var splitItem = shared.splitItem;

  // the run a merge's paragraph ended with, which its inverse splits after
  var merges = new WeakMap();
  // `setListStart`s that make a list continue another, whose style it takes
  // and which it may join; as in the core, no op takes that back
  var continuations = new WeakSet();

  // what the page took away, by id: a restore puts that back, not a copy
  var removed = new Map();

  /// The element @p id names in the model, or in what the page took away: the
  /// session may have ordered an edit there first. Throws where there is none.
  function byId(id) {
    var found = addressed(id);
    removed.forEach(function (element) {
      // what a merge left of a paragraph holds nothing the session knows
      if (found === null && element.odrRemovedFrom.moved === undefined) {
        found =
          element.getAttribute("data-odr-id") === String(id)
            ? element
            : element.querySelector('[data-odr-id="' + String(id) + '"]');
      }
    });
    if (found === null) {
      throw new Error("no element " + id);
    }
    return found;
  }

  // what a text op's run held before and after the step that made it, by op
  var texts = new WeakMap();

  /// The `deleteText` and `insertText` that turn @p before into @p after in
  /// run @p id.
  function textOps(id, before, after) {
    var ops = [];
    var difference = odr.editing.textDifference(before, after);
    var offset = difference.offset;
    if (difference.deleted !== "") {
      ops.push({
        op: "deleteText",
        id: id,
        offset: offset,
        text: difference.deleted,
      });
    }
    if (difference.inserted !== "") {
      ops.push({
        op: "insertText",
        id: id,
        offset: offset,
        text: difference.inserted,
      });
    }
    ops.forEach(function (op) {
      texts.set(op, { before: before, after: after });
    });
    return ops;
  }

  function setRunText(run, text) {
    var before = run.textContent;
    if (text === before) {
      return null; // an edit that changes nothing is not an operation
    }
    return {
      ops: textOps(idOf(run), before, text),
      apply: function () {
        run.textContent = text;
      },
      revert: function () {
        run.textContent = before;
      },
    };
  }

  /// A run beside @p anchor, cloned from it so it lands in the same parent -
  /// which is what gives it the same style on replay.
  /// @p given is the id another participant created it under; else a fresh
  /// one. The same holds for every builder that creates.
  function insertRun(anchor, where, text, given) {
    var id = given === undefined ? mint() : given;
    var run = shellCopy(anchor, id);
    run.textContent = text;
    var op = { op: "insertRun", text: text, id: id };
    op[where] = idOf(anchor);
    return {
      run: run,
      ops: [op],
      apply: function () {
        anchor.parentNode.insertBefore(
          run,
          where === "after" ? anchor.nextSibling : anchor,
        );
      },
      revert: function () {
        run.parentNode.removeChild(run);
      },
    };
  }

  /// The first run of a paragraph that holds none: what a reader types into
  /// after Enter.
  function appendRun(paragraph, text, given) {
    var id = given === undefined ? mint() : given;
    var run = document.createElement("x-s");
    run.setAttribute("data-odr-id", String(id));
    run.textContent = text;
    return {
      run: run,
      ops: [{ op: "insertRun", parent: idOf(paragraph), text: text, id: id }],
      apply: function () {
        // ahead of the line box, which is the paragraph's last child
        paragraph.insertBefore(run, paragraph.lastChild);
        refreshLineBox(paragraph);
      },
      revert: function () {
        paragraph.removeChild(run);
        refreshLineBox(paragraph);
      },
    };
  }

  /// A line break beside the run @p anchor, or last in the paragraph
  /// @p anchor where @p where is `"parent"`. The empty `x-s` after the `<br>`
  /// is what the renderer writes for the style of the line it opens.
  function insertLineBreak(anchor, where, given) {
    var id = given === undefined ? mint() : given;
    var lineBreak = document.createElement("br");
    lineBreak.setAttribute("data-odr-id", String(id));
    var styled = document.createElement("x-s");
    if (where !== "parent" && anchor.hasAttribute("style")) {
      styled.setAttribute("style", anchor.getAttribute("style"));
    }
    var paragraph = where === "parent" ? anchor : paragraphOf(anchor);
    var op = { op: "insertLineBreak", id: id };
    op[where] = idOf(anchor);
    return {
      element: lineBreak,
      ops: [op],
      apply: function () {
        var parent = where === "parent" ? anchor : anchor.parentNode;
        var before =
          where === "parent"
            ? lineBoxOf(anchor)
            : where === "after"
              ? anchor.nextSibling
              : anchor;
        parent.insertBefore(lineBreak, before);
        parent.insertBefore(styled, before);
        refreshLineBox(paragraph);
      },
      revert: function () {
        lineBreak.parentNode.removeChild(lineBreak);
        styled.parentNode.removeChild(styled);
        refreshLineBox(paragraph);
      },
    };
  }

  /// The frame the renderer draws around a picture of @p image, placed by
  /// @p style, the `img` filling it.
  function pictureFrame(image, id, style) {
    var frame = document.createElement("div");
    frame.setAttribute(
      "style",
      style + "width:" + image.width + ";height:" + image.height + ";",
    );
    frame.setAttribute("data-odr-id", String(id));
    var picture = document.createElement("img");
    picture.setAttribute(
      "style",
      "position:absolute;left:0;top:0;width:100%;height:100%",
    );
    picture.setAttribute("alt", "");
    picture.setAttribute("src", "data:" + image.type + ";base64," + image.data);
    frame.appendChild(picture);
    return frame;
  }

  /// The `insertImage` op of @p image, yet to be placed.
  function imageOp(image, id) {
    return {
      op: "insertImage",
      id: id,
      data: image.data,
      type: image.type,
      width: image.width,
      height: image.height,
    };
  }

  /// A picture of @p image (`{data, type, width, height}`) as a character,
  /// placed as `insertLineBreak` places a line break.
  function insertImage(anchor, where, image, given) {
    var id = given === undefined ? mint() : given;
    var frame = pictureFrame(
      image,
      id,
      "position:relative;display:inline-block;",
    );
    var paragraph = where === "parent" ? anchor : paragraphOf(anchor);
    var op = imageOp(image, id);
    op[where] = idOf(anchor);
    return {
      element: frame,
      ops: [op],
      apply: function () {
        var parent = where === "parent" ? anchor : anchor.parentNode;
        var before =
          where === "parent"
            ? lineBoxOf(anchor)
            : where === "after"
              ? anchor.nextSibling
              : anchor;
        parent.insertBefore(frame, before);
        refreshLineBox(paragraph);
      },
      revert: function () {
        frame.parentNode.removeChild(frame);
        refreshLineBox(paragraph);
      },
    };
  }

  /// A comment of @p note (`{author, date, text}`), placed as
  /// `insertLineBreak` places a line break; marked up as the render marks one.
  function insertAnnotation(anchor, where, note, given) {
    var id = given === undefined ? mint() : given;
    var marker = document.createElement("x-annotation");
    marker.setAttribute("tabindex", "0");
    marker.setAttribute("contenteditable", "false");
    marker.setAttribute("aria-label", "comment");
    marker.setAttribute("data-odr-id", id);
    var aside = marker.appendChild(document.createElement("aside"));
    aside.setAttribute("contenteditable", "true");
    var date = /^\d{4}-\d\d-\d\dT\d\d:\d\d/.test(note.date || "")
      ? note.date.slice(0, 10) + " " + note.date.slice(11, 16)
      : note.date || "";
    var head = [note.author || "", date].filter(Boolean).join(", ");
    if (head !== "") {
      var line = aside.appendChild(document.createElement("div"));
      line.className = "odr-annotation-head";
      line.setAttribute("contenteditable", "false");
      line.textContent = head;
    }
    // a local one names its paragraph and run, so its text edits at once;
    // another participant's has the names its op gave, if any
    var named = function (name) {
      return name !== undefined ? name : given === undefined ? mint() : null;
    };
    var text = aside.appendChild(document.createElement("x-p"));
    text.style.display = "block";
    var paragraphId = named(note.paragraph);
    if (paragraphId !== null) {
      text.setAttribute("data-odr-id", paragraphId);
    }
    var runId = null;
    if (note.text) {
      runId = named(note.run);
      var run = text.appendChild(document.createElement("x-s"));
      if (runId !== null) {
        run.setAttribute("data-odr-id", runId);
      }
      run.textContent = note.text;
    }
    text.appendChild(document.createElement(note.text ? "wbr" : "br"));

    var paragraph = where === "parent" ? anchor : paragraphOf(anchor);
    var op = {
      op: "insertAnnotation",
      id: id,
      author: note.author || "",
      date: note.date || "",
      text: note.text || "",
    };
    if (paragraphId !== null) {
      op.paragraph = paragraphId;
    }
    if (runId !== null) {
      op.run = runId;
    }
    op[where] = idOf(anchor);
    return {
      element: marker,
      ops: [op],
      apply: function () {
        var parent = where === "parent" ? anchor : anchor.parentNode;
        var before =
          where === "parent"
            ? lineBoxOf(anchor)
            : where === "after"
              ? anchor.nextSibling
              : anchor;
        parent.insertBefore(marker, before);
        refreshLineBox(paragraph);
      },
      revert: function () {
        marker.parentNode.removeChild(marker);
        refreshLineBox(paragraph);
      },
    };
  }

  /// A picture of @p image on the slide or drawing page @p page, at
  /// `image.x` and `image.y`.
  function placeImage(page, image, given) {
    var id = given === undefined ? mint() : given;
    var frame = pictureFrame(
      image,
      id,
      "display:block;position:absolute;left:" +
        image.x +
        ";top:" +
        image.y +
        ";",
    );
    var op = imageOp(image, id);
    op.page = pageIdOf(page);
    op.x = image.x;
    op.y = image.y;
    return {
      element: frame,
      ops: [op],
      apply: function () {
        page.insertBefore(frame, given === undefined ? null : unordered(page));
      },
      revert: function () {
        page.removeChild(frame);
      },
    };
  }

  /// The first child of @p layer that waits for the session's answer: what
  /// another participant put there lies under it. Null for none.
  function unordered(layer) {
    return (
      Array.prototype.find.call(layer.children, function (child) {
        return shared.sent.inserted(child.getAttribute("data-odr-id"));
      }) || null
    );
  }

  /// @p stroke, as `strokeFrame` takes it, on @p layer: a page, or a paragraph,
  /// ahead of whose text it then stands as in the file.
  function insertStroke(layer, stroke, given) {
    var onPage = layer.hasAttribute("data-odr-page");
    var id = given === undefined ? mint() : given;
    var op = {
      op: "insertStroke",
      id: id,
      points: stroke.points,
      color: stroke.color,
      width: stroke.width,
    };
    if (onPage) {
      op.page = pageIdOf(layer);
    } else {
      op.paragraph = idOf(layer);
    }
    var frame = odr.editing.strokeFrame(stroke);
    frame.setAttribute("data-odr-id", String(id));
    return {
      element: frame,
      ops: [op],
      apply: function () {
        var own = given === undefined ? null : unordered(layer);
        var next = onPage ? own : layer.firstChild;
        // past the lines drawn before, to lie over them
        while (
          !onPage &&
          next !== own &&
          next !== null &&
          next.nodeType === 1 &&
          (next.matches(MARKER) || takesNoRoom(next))
        ) {
          next = next.nextSibling;
        }
        layer.insertBefore(frame, next);
      },
      revert: function () {
        frame.remove();
      },
    };
  }

  /// The empty, unaddressed `x-s` the renderer writes after line break
  /// @p element, or null.
  function styledLineOf(element) {
    var next = element.nextSibling;
    return element.nodeName === "BR" &&
      next !== null &&
      next.nodeName === "X-S" &&
      !next.hasAttribute("data-odr-id") &&
      next.firstChild === null
      ? next
      : null;
  }

  function removeElement(element) {
    var parent = element.parentNode;
    var styled = styledLineOf(element);
    var at = styled === null ? element.nextSibling : styled.nextSibling;
    var paragraph = element.nodeName === "BR" ? paragraphOf(element) : null;
    return {
      ops: [{ op: "removeElement", id: idOf(element) }],
      apply: function () {
        leaving(element);
        removed.set(String(idOf(element)), element);
        parent.removeChild(element);
        if (styled !== null) {
          parent.removeChild(styled);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
      },
      revert: function () {
        removed.delete(String(idOf(element)));
        putBack(parent, element, at);
        if (styled !== null) {
          parent.insertBefore(styled, element.nextSibling);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
      },
    };
  }

  /// Notes where @p element sits, for a restore the session sends.
  function leaving(element) {
    var styled = styledLineOf(element);
    element.odrRemovedFrom = {
      parent: element.parentNode,
      next: pastBlanks((styled || element).nextSibling),
      styled: styled,
    };
  }

  /// Puts @p element back where it left, as the core does: ahead of what
  /// followed it, wherever that went meanwhile. Throws where that is gone.
  function putReturning(element) {
    var from = element.odrRemovedFrom;
    while (
      from.next !== null &&
      from.next.parentNode === null &&
      from.next.odrRemovedFrom !== undefined
    ) {
      from = from.next.odrRemovedFrom;
    }
    var next = from.next;
    if (next !== null && next.parentNode === null && !isLineBox(next)) {
      throw new Error("what followed the element is gone");
    }
    var parent = next === null ? null : next.parentNode;
    putBack(parent === null ? from.parent : parent, element, next);
  }

  /// @p node or the first after it that is no space between elements, which
  /// stays where it is as an edit moves those.
  function pastBlanks(node) {
    while (node !== null && node.nodeType === 3 && !/\S/.test(node.data)) {
      node = node.nextSibling;
    }
    return node;
  }

  /// Whether something other than the line box follows @p node.
  function followedByContent(node) {
    for (var next = node.nextSibling; next !== null; next = next.nextSibling) {
      if (!isLineBox(next)) {
        return true;
      }
    }
    return false;
  }

  /// Splits @p element after @p stays - one of its children, or null to move
  /// all of them - into a copy of itself, the one in @p copies on a redo, as
  /// later steps hold it. The line box is the paragraph's own and stays out of
  /// the move.
  function splitLevel(element, stays, id, undoLog, copies) {
    var copy = copies.get(element) || shellCopy(element, id);
    copies.set(element, copy);
    element.parentNode.insertBefore(copy, element.nextSibling);
    undoLog.push(function () {
      copy.textContent = "";
      copy.parentNode.removeChild(copy);
    });

    // What moved, in order, rather than a sibling captured per node: the one
    // after the last of them is the line box, which `refreshLineBox` replaces.
    var moved = [];
    var node = stays === null ? element.firstChild : stays.nextSibling;
    while (node !== null) {
      var next = node.nextSibling;
      if (!isLineBox(node) && !(node.matches && node.matches(MARKER))) {
        moved.push(node);
        copy.appendChild(node);
      }
      node = next;
    }
    undoLog.push(function () {
      var box = lineBoxOf(element);
      for (var i = 0; i < moved.length; ++i) {
        element.insertBefore(moved[i], box);
      }
    });
    return copy;
  }

  /// No `after` splits before every child, stated as an absent key.
  function splitOp(paragraph, after, id) {
    var op = { op: "splitParagraph", paragraph: idOf(paragraph), id: id };
    if (after !== null) {
      op.after = idOf(after);
    }
    return op;
  }

  /// Splits @p paragraph after @p after - one of its runs, or null to move
  /// everything. Every span and link on the way up is split too.
  function splitParagraph(paragraph, after, given) {
    var id = given === undefined ? mint() : given;
    var undoLog = [];
    var copies = new Map();
    var tail = null;

    return {
      get tail() {
        return tail;
      },
      ops: [splitOp(paragraph, after, id)],
      apply: function () {
        undoLog = [];
        var stays = after;
        var level = after === null ? paragraph : after.parentNode;
        while (level !== paragraph) {
          // as the core does: a wrapper with nothing after the cut stays whole
          if (followedByContent(stays)) {
            splitLevel(level, stays, null, undoLog, copies);
          }
          stays = level;
          level = level.parentNode;
        }
        tail = splitLevel(paragraph, stays, id, undoLog, copies);
        var unsplit = splitItem(paragraph, tail);
        if (unsplit !== null) {
          undoLog.push(unsplit);
        }
        refreshLineBox(paragraph);
        refreshLineBox(tail);
      },
      revert: function () {
        for (var i = undoLog.length - 1; i >= 0; --i) {
          undoLog[i]();
        }
        undoLog = [];
        refreshLineBox(paragraph);
        tail = null;
      },
    };
  }

  /// Moves the places of what was taken from the end of @p paragraph and of
  /// @p next as a merge joins them, @p moved what goes over. Answers what takes
  /// that back.
  function rejoin(paragraph, next, moved) {
    var changes = [];
    removed.forEach(function (element) {
      var from = element.odrRemovedFrom;
      var last = from.next === null || isLineBox(from.next);
      var first = from.parent === paragraph;
      if (!last || !(first ? moved.length > 0 : from.parent === next)) {
        return;
      }
      var now = Object.assign({}, from, {
        parent: paragraph,
        next: first ? moved[0] : null,
      });
      element.odrRemovedFrom = now;
      changes.push({ element: element, from: from, now: now });
    });
    return function () {
      changes.forEach(function (change) {
        if (change.element.odrRemovedFrom === change.now) {
          change.element.odrRemovedFrom = change.from;
        }
      });
    };
  }

  /// Splits @p paragraph after @p after, or before all of it where that is
  /// null, into @p back: the paragraph a merge took returns where it was, with
  /// the lists that left empty.
  function unmergeParagraph(paragraph, after, back) {
    var from = back.odrRemovedFrom;
    var undoLog = [];

    /// @p stays, or the last after it that no op names and the merge did not
    /// bring: what is left of @p paragraph there.
    function pastOwn(level, stays) {
      var node = stays === null ? level.firstChild : stays.nextSibling;
      while (
        node !== null &&
        !isLineBox(node) &&
        from.moved.indexOf(node) === -1 &&
        !(
          node.nodeType === 1 &&
          (node.hasAttribute("data-odr-id") ||
            node.querySelector("[data-odr-id]") !== null)
        )
      ) {
        stays = node;
        node = node.nextSibling;
      }
      return stays;
    }

    function revert() {
      for (var i = undoLog.length - 1; i >= 0; --i) {
        undoLog[i]();
      }
      undoLog = [];
      removed.set(String(idOf(back)), back);
      refreshLineBox(paragraph);
      renumber();
    }

    function putHeld(element) {
      putReturning(element);
      undoLog.push(function () {
        element.parentNode.removeChild(element);
      });
    }

    return {
      ops: [],
      apply: function () {
        if (from.moved === undefined) {
          throw new Error("no merge took that paragraph");
        }
        var stays = after;
        var level = after === null ? paragraph : after.parentNode;
        while (level !== paragraph) {
          stays = pastOwn(level, stays);
          if (followedByContent(stays)) {
            splitLevel(level, stays, null, undoLog, new Map());
          }
          stays = level;
          level = level.parentNode;
        }
        stays = pastOwn(paragraph, stays);
        try {
          from.holders.forEach(putHeld);
          putHeld(back);
          if (paragraphAfter(paragraph) !== back) {
            throw new Error("the merged paragraph does not follow");
          }
        } catch (error) {
          revert();
          throw error;
        }
        var node = stays === null ? paragraph.firstChild : stays.nextSibling;
        var moved = [];
        while (node !== null) {
          var next = node.nextSibling;
          if (!isLineBox(node) && !(node.matches && node.matches(MARKER))) {
            moved.push(node);
            back.insertBefore(node, lineBoxOf(back));
          }
          node = next;
        }
        undoLog.push(function () {
          var box = lineBoxOf(paragraph);
          moved.forEach(function (each) {
            paragraph.insertBefore(each, box);
          });
        });
        from.rejoined();
        removed.delete(String(idOf(back)));
        // taken from the end of @p paragraph since the merge
        removed.forEach(function (element) {
          var left = element.odrRemovedFrom;
          if (left.parent === paragraph && left.next === moved[0]) {
            left.next = null;
          }
        });
        refreshLineBox(paragraph);
        refreshLineBox(back);
        renumber();
      },
      revert: revert,
    };
  }

  /// @p paragraph takes the children of the paragraph after it, which goes.
  function mergeParagraph(paragraph) {
    var next = null;
    var listed = false;
    var undoLog = [];
    var op = {
      op: "mergeParagraph",
      paragraph: idOf(paragraph),
      next: idOf(paragraphAfter(paragraph)),
    };
    // its own, not one of a text box it holds
    var addressed = Array.prototype.filter.call(
      paragraph.querySelectorAll("[data-odr-id]"),
      function (element) {
        return element.parentElement.closest("x-p[data-odr-id]") === paragraph;
      },
    );
    merges.set(
      op,
      addressed.length === 0 ? null : idOf(addressed[addressed.length - 1]),
    );
    return {
      ops: [op],
      apply: function () {
        undoLog = [];
        next = paragraphAfter(paragraph);
        var parent = next.parentNode;
        listed = isListBox(parent);
        var at = next.nextSibling;
        undoLog.push(function () {
          parent.insertBefore(next, at);
        });
        leaving(next);
        var from = next.odrRemovedFrom;
        from.moved = [];
        from.holders = [];

        var node = next.firstChild;
        while (node !== null) {
          var following = node.nextSibling;
          if (!isLineBox(node) && !(node.matches && node.matches(MARKER))) {
            (function (moved, from, back) {
              undoLog.push(function () {
                from.insertBefore(moved, back);
              });
            })(node, next, following);
            paragraph.insertBefore(node, paragraph.lastChild);
            from.moved.push(node);
          }
          node = following;
        }
        from.rejoined = rejoin(paragraph, next, from.moved);
        undoLog.push(from.rejoined);
        parent.removeChild(next);
        removed.set(String(idOf(next)), next);
        // as the core does: the item and the lists that leaves empty go
        var box = parent;
        while (isListBox(box) && box.firstElementChild === null) {
          (function (emptied, holder, after) {
            undoLog.push(function () {
              holder.insertBefore(emptied, after);
            });
          })(box, box.parentNode, box.nextSibling);
          leaving(box);
          from.holders.unshift(box);
          var above = box.parentNode;
          above.removeChild(box);
          box = above;
        }
        refreshLineBox(paragraph);
        if (listed) {
          renumber();
        }
      },
      revert: function () {
        removed.delete(String(idOf(next)));
        for (var i = undoLog.length - 1; i >= 0; --i) {
          undoLog[i]();
        }
        undoLog = [];
        refreshLineBox(paragraph);
        refreshLineBox(next);
        if (listed) {
          renumber();
        }
      },
    };
  }

  /// Puts @p element's `style` attribute back to @p before.
  function restoreStyle(element, before) {
    // Chrome serialises a declaration set through `style` into an empty
    // attribute after a bare `removeAttribute`, so it is stated first
    element.setAttribute("style", before === null ? "" : before);
    if (before === null) {
      element.removeAttribute("style");
    }
  }

  /// The colour @p run states or takes from what it is in, null for automatic
  /// or none; the computed one is also what a highlight, a link or the dark
  /// sheet makes of it. Where null gives a link's colour back, an automatic
  /// one is the black or white it shows.
  function statedColor(run) {
    for (var at = run; at !== null && at !== root; at = at.parentElement) {
      var color = at.style.color;
      if (
        /^var\(/.test(color) &&
        run.closest("a") !== null &&
        odr.editing.automaticColor(run) === "inherit"
      ) {
        var shown = getComputedStyle(run).getPropertyValue("--odr-auto-color");
        return shown.trim() === "#ffffff" ? "#ffffff" : "#000000";
      }
      if (color !== "") {
        return hexOf(color);
      }
    }
    return null;
  }

  /// States @p style on @p run as the renderer writes it; undo puts the
  /// attribute back as it was.
  function setRunStyle(run, style) {
    var before = run.getAttribute("style");
    var shown = styleOf(run);
    shown.color = statedColor(run);
    // the dark sheet shows none
    shown.highlight = hexOf(run.style.backgroundColor);
    var from = {};
    for (var key in style) {
      if (Object.prototype.hasOwnProperty.call(style, key)) {
        from[key] = shown[key];
      }
    }
    // the wire has no unsized run
    if (from.size === null) {
      from.size = "12pt";
    }
    return {
      ops: [{ op: "setTextStyle", id: idOf(run), from: from, style: style }],
      apply: function () {
        paint(run, style);
      },
      revert: function () {
        restoreStyle(run, before);
      },
    };
  }

  /// States @p style on @p paragraph as `translate_paragraph_style` writes
  /// it, a null `indent` or `firstLine` taking its own away; undo puts the
  /// attribute back as it was.
  function setParagraphStyle(paragraph, style) {
    var before = paragraph.getAttribute("style");
    var from = {};
    if (style.align !== undefined) {
      from.align = alignOf(paragraph) || "left";
    }
    if (style.indent !== undefined) {
      from.indent =
        paragraph.style.marginLeft === ""
          ? null
          : centimetres(indentOf(paragraph));
    }
    if (style.firstLine !== undefined) {
      from.firstLine =
        paragraph.style.textIndent === ""
          ? null
          : centimetres(
              pixels(window.getComputedStyle(paragraph).textIndent, 0),
            );
    }
    return {
      ops: [
        {
          op: "setParagraphStyle",
          id: idOf(paragraph),
          from: from,
          style: style,
        },
      ],
      apply: function () {
        if (style.align !== undefined) {
          paragraph.style.textAlign = style.align;
        }
        if (style.indent !== undefined) {
          paragraph.style.marginLeft =
            style.indent === null ? "" : style.indent;
        }
        if (style.firstLine !== undefined) {
          paragraph.style.textIndent =
            style.firstLine === null ? "" : style.firstLine;
        }
      },
      revert: function () {
        restoreStyle(paragraph, before);
      },
    };
  }

  function insertParagraph(after, given) {
    var id = given === undefined ? mint() : given;
    var paragraph = shellCopy(after, id);
    paragraph.appendChild(document.createElement("br"));
    return {
      paragraph: paragraph,
      ops: [{ op: "insertParagraph", after: idOf(after), id: id }],
      apply: function () {
        after.parentNode.insertBefore(paragraph, after.nextSibling);
      },
      revert: function () {
        paragraph.parentNode.removeChild(paragraph);
      },
    };
  }

  // the values of `align`, which `setParagraphStyle` carries
  var alignments = ["left", "center", "right", "justify"];

  /// The first family of a computed `font-family`, unquoted.
  function familyOf(computed) {
    return odr.firstFontFamily(computed);
  }

  /// Where @p run sits against the baseline: `vertical-align` is not
  /// inherited, so a wrapper up to the paragraph may state it.
  function positionOf(run) {
    var at = run;
    for (; at !== null && at.tagName !== "X-P"; at = at.parentElement) {
      var align = window.getComputedStyle(at).verticalAlign;
      if (align === "super" || align === "sub") {
        return align;
      }
    }
    return "normal";
  }

  /// The style @p run shows, as the wire spells it; computed, so what a
  /// wrapper or the paragraph gives it counts.
  function styleOf(run) {
    var computed = window.getComputedStyle(run);
    var weight = computed.fontWeight;
    var lines = computed.textDecorationLine || computed.textDecoration || "";
    // the size the document states, not the one `odr.setTextScale` shows
    var px =
      parseFloat(computed.fontSize) /
      (odr.getTextScale ? odr.getTextScale() : 1);
    return {
      font: familyOf(computed.fontFamily),
      position: positionOf(run),
      bold: weight === "bold" || weight === "bolder" || Number(weight) >= 600,
      italic:
        computed.fontStyle === "italic" || computed.fontStyle === "oblique",
      underline: lines.indexOf("underline") !== -1,
      strikethrough: lines.indexOf("line-through") !== -1,
      highlight: hexOf(computed.backgroundColor),
      color: hexOf(computed.color),
      size: isNaN(px) ? null : String(Math.round(px * 75) / 100) + "pt",
    };
  }

  /// The alignment @p paragraph shows, as the wire spells it; `start` and
  /// `end` resolved against its direction.
  function alignOf(paragraph) {
    var computed = window.getComputedStyle(paragraph);
    var align = computed.textAlign;
    var rtl = computed.direction === "rtl";
    if (align === "start") {
      return rtl ? "right" : "left";
    }
    if (align === "end") {
      return rtl ? "left" : "right";
    }
    return alignments.indexOf(align) === -1 ? null : align;
  }

  /// Writes @p style into @p run's `style` attribute as `translate_text_style`
  /// does: one `text-decoration` for both lines, none for a highlight removed.
  function paint(run, style) {
    var css = run.style;
    if (style.bold !== undefined) {
      css.fontWeight = style.bold ? "bold" : "normal";
    }
    if (style.italic !== undefined) {
      css.fontStyle = style.italic ? "italic" : "normal";
    }
    if (style.underline !== undefined || style.strikethrough !== undefined) {
      var shown = styleOf(run);
      var underline =
        style.underline !== undefined ? style.underline : shown.underline;
      var strikethrough =
        style.strikethrough !== undefined
          ? style.strikethrough
          : shown.strikethrough;
      var lines = [];
      if (underline) {
        lines.push("underline");
      }
      if (strikethrough) {
        lines.push("line-through");
      }
      if (lines.length === 0) {
        css.removeProperty("text-decoration");
      } else {
        css.textDecoration = lines.join(" ");
      }
    }
    if (style.color === null) {
      css.color = odr.editing.automaticColor(run);
    } else if (style.color !== undefined) {
      css.color = style.color;
    }
    if (style.highlight !== undefined) {
      if (style.highlight === null) {
        css.removeProperty("background-color");
        css.removeProperty("--odr-auto-color");
      } else {
        css.backgroundColor = style.highlight;
        var rgb = parseInt(style.highlight.slice(1), 16);
        var dark =
          299 * (rgb >> 16) + 587 * ((rgb >> 8) & 255) + 114 * (rgb & 255) <
          128000;
        css.setProperty("--odr-auto-color", dark ? "#ffffff" : "initial");
      }
    }
    if (style.size !== undefined) {
      css.fontSize = style.size;
    }
    if (style.font !== undefined) {
      css.fontFamily = '"' + style.font.replace(/["\\]/g, "\\$&") + '"';
    }
    if (style.position !== undefined) {
      css.verticalAlign =
        style.position === "normal" ? "baseline" : style.position;
    }
  }

  // the properties the renderer writes a frame's box into, by `setFrameBox`
  // key
  var boxProperties = { x: "left", y: "top", width: "width", height: "height" };

  /// States @p box, lengths by `setFrameBox` key, on @p frame.
  function setFrameBox(frame, box) {
    var before = {};
    var from = {};
    var shown = shownOf(frame);
    var laidOut = {
      x: shown.offsetLeft,
      y: shown.offsetTop,
      width: shown.offsetWidth,
      height: shown.offsetHeight,
    };
    Object.keys(box).forEach(function (key) {
      before[key] = frame.style[boxProperties[key]];
      // the op states a length also where the file leaves it open
      from[key] = /\d/.test(before[key])
        ? before[key]
        : centimetres(laidOut[key]);
    });
    var assign = function (lengths) {
      Object.keys(lengths).forEach(function (key) {
        frame.style[boxProperties[key]] = lengths[key];
      });
    };
    return {
      ops: [{ op: "setFrameBox", id: idOf(frame), from: from, box: box }],
      apply: function () {
        assign(box);
      },
      revert: function () {
        assign(before);
      },
    };
  }

  /// What shows @p element of the model, itself outside a view's pages.
  function shownOf(element) {
    var view = viewAdapter();
    return view ? view.shown(element) : element;
  }

  // A new slide or text box clones a template, the renderer's output for what
  // an insert copies (`structure-editing.md` section 6).

  function slideTemplates() {
    return Array.prototype.slice.call(
      document.querySelectorAll("template.odr-slide-template"),
    );
  }

  /// A clone of @p template: a created id on each element its @p attributes
  /// list, every other id dropped. @p given holds the ids per attribute that
  /// another participant created them under, null for fresh ones.
  function instantiate(template, attributes, given) {
    var fragment = template.content.cloneNode(true);
    var fresh = {};
    var minted = {};
    attributes.forEach(function (attribute) {
      minted[attribute] = (template.getAttribute(attribute) || "")
        .split(" ")
        .filter(function (id) {
          return id !== "";
        })
        .map(function (id, at) {
          var element = fragment.querySelector('[data-odr-id="' + id + '"]');
          var created = given === null ? mint() : given[attribute][at];
          if (element !== null) {
            fresh[created] = element;
          }
          return created;
        });
    });
    Array.prototype.forEach.call(
      fragment.querySelectorAll("[data-odr-id]"),
      function (element) {
        element.removeAttribute("data-odr-id");
      },
    );
    Object.keys(fresh).forEach(function (id) {
      fresh[id].setAttribute("data-odr-id", id);
    });
    return { fragment: fragment, ids: minted, elements: fresh };
  }

  /// The step that puts a slide of the @p layout -th template at @p index;
  /// @p given is the op of another participant's, for its ids.
  function slideInsertion(index, layout, given) {
    var all = pages();
    var page = instantiate(
      slideTemplates()[layout],
      ["data-odr-frames", "data-odr-paragraphs"],
      given === undefined
        ? null
        : {
            "data-odr-frames": given.frames,
            "data-odr-paragraphs": given.paragraphs,
          },
    );
    var id = given === undefined ? mint() : given.id;
    var slide = page.fragment.querySelector(".odr-page-outer");
    slide.setAttribute("data-odr-page", String(id));
    // a page background's rule may come with it
    var nodes = Array.prototype.slice.call(page.fragment.childNodes);
    var parent = all[0].parentNode;
    var before =
      index < all.length ? all[index] : all[all.length - 1].nextSibling;
    return {
      slide: slide,
      ops: [
        {
          op: "insertSlide",
          index: index,
          layout: layout,
          id: id,
          frames: page.ids["data-odr-frames"],
          paragraphs: page.ids["data-odr-paragraphs"],
        },
      ],
      apply: function () {
        nodes.forEach(function (node) {
          parent.insertBefore(node, before);
        });
      },
      revert: function () {
        nodes.forEach(function (node) {
          parent.removeChild(node);
        });
      },
    };
  }

  function slideRemoval(slide) {
    var parent = slide.parentNode;
    var next = slide.nextSibling;
    var id = pageIdOf(slide);
    return {
      ops: [{ op: "removeSlide", page: id }],
      apply: function () {
        leaving(slide);
        removed.set(String(id), slide);
        parent.removeChild(slide);
      },
      revert: function () {
        removed.delete(String(id));
        parent.insertBefore(slide, next);
      },
    };
  }

  function slideMove(slide, index) {
    var parent = slide.parentNode;
    var next = slide.nextSibling;
    var all = pages();
    var others = all.filter(function (page) {
      return page !== slide;
    });
    var before =
      index < others.length
        ? others[index]
        : others[others.length - 1].nextSibling;
    return {
      ops: [
        {
          op: "moveSlide",
          page: pageIdOf(slide),
          from: all.indexOf(slide),
          index: index,
        },
      ],
      apply: function () {
        parent.insertBefore(slide, before);
      },
      revert: function () {
        parent.insertBefore(slide, next);
      },
    };
  }

  /// The step that puts a text box at @p box on @p page; @p given is the op
  /// of another participant's, for its ids.
  function textBoxInsertion(page, box, given) {
    var made = instantiate(
      document.querySelector("template.odr-text-box-template"),
      ["data-odr-frame", "data-odr-paragraph"],
      given === undefined
        ? null
        : {
            "data-odr-frame": [given.id],
            "data-odr-paragraph": [given.paragraph],
          },
    );
    var frameId = made.ids["data-odr-frame"][0];
    var frame = made.elements[frameId];
    frame.style.left = box.x;
    frame.style.top = box.y;
    frame.style.width = box.width;
    frame.style.height = box.height;
    return {
      frame: frame,
      ops: [
        {
          op: "insertTextBox",
          page: pageIdOf(page),
          x: box.x,
          y: box.y,
          width: box.width,
          height: box.height,
          id: frameId,
          paragraph: made.ids["data-odr-paragraph"][0],
        },
      ],
      apply: function () {
        page.insertBefore(frame, given === undefined ? null : unordered(page));
      },
      revert: function () {
        page.removeChild(frame);
      },
    };
  }

  Object.assign(shared, {
    merges: merges,
    continuations: continuations,
    removed: removed,
    byId: byId,
    texts: texts,
    textOps: textOps,
    setRunText: setRunText,
    insertRun: insertRun,
    appendRun: appendRun,
    insertLineBreak: insertLineBreak,
    insertImage: insertImage,
    insertAnnotation: insertAnnotation,
    placeImage: placeImage,
    insertStroke: insertStroke,
    styledLineOf: styledLineOf,
    removeElement: removeElement,
    leaving: leaving,
    putReturning: putReturning,
    splitParagraph: splitParagraph,
    unmergeParagraph: unmergeParagraph,
    mergeParagraph: mergeParagraph,
    setRunStyle: setRunStyle,
    setParagraphStyle: setParagraphStyle,
    insertParagraph: insertParagraph,
    alignments: alignments,
    styleOf: styleOf,
    alignOf: alignOf,
    boxProperties: boxProperties,
    setFrameBox: setFrameBox,
    shownOf: shownOf,
    slideTemplates: slideTemplates,
    slideInsertion: slideInsertion,
    slideRemoval: slideRemoval,
    slideMove: slideMove,
    textBoxInsertion: textBoxInsertion,
  });
})();
