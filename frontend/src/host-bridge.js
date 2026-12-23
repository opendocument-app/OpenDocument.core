// `HtmlConfig::host_message_handler`: every `odr.on*` callback as one JSON
// `{type, detail}` string. Last in the body, so it replaces the defaults.
// `HtmlConfig::host_origin`: the same to the page around this frame, which
// also calls the API of this page (`editing.md` decision 2).
(function () {
  "use strict";

  var odr = (window.odr = window.odr || {});

  // The origin the page around this frame must have, null for none. `*` and
  // `null` are no origin: either would answer any page.
  function statedOrigin() {
    if (typeof odr.hostOrigin !== "string" || window.parent === window) {
      return null;
    }
    try {
      var origin = new URL(odr.hostOrigin).origin;
      return origin === "null" ? null : origin;
    } catch (e) {
      return null;
    }
  }
  var origin = statedOrigin();

  function post(message) {
    window.parent.postMessage(JSON.stringify(message), origin);
  }

  function handler() {
    if (typeof odr.hostMessageHandler !== "string") {
      return null;
    }
    // called on its parent: a WebKit `postMessage` throws without its handler
    var path = odr.hostMessageHandler.split(".");
    var method = path.pop();
    var target = window;
    for (var i = 0; i < path.length && target; ++i) {
      target = target[path[i]];
    }
    if (!target || typeof target[method] !== "function") {
      return null;
    }
    // a string, because an Android `addJavascriptInterface` method takes no
    // object
    return function (message) {
      target[method](JSON.stringify(message));
    };
  }

  // What the host may call: what takes and answers JSON. Not what takes a
  // function or an element, nor what the scripts of the page share.
  var calls = [
    "getCapabilities",
    "getZoom",
    "isZoomFitted",
    "setZoom",
    "adjustZoom",
    "resetZoom",
    "setColorScheme",
    "getTextScale",
    "setTextScale",
    "getPageCount",
    "getPage",
    "setPage",
    "getPosition",
    "setPosition",
    "preparePrint",
    "chunks.loadAll",
    "fonts.missing",
    "fonts.add",
    "search",
    "searchNext",
    "searchPrevious",
    "searchDone",
    "resetSearch",
    "goToCell",
    "sheet.setGrid",
    "sheet.hasGrid",
    "generateDiff",
    "pagination.getOptions",
    "pagination.setOptions",
    "pagination.getState",
    "pagination.getPages",
    "presentation.start",
    "presentation.stop",
    "presentation.next",
    "presentation.previous",
    "presentation.state",
    "readAloud.start",
    "readAloud.next",
    "readAloud.previous",
    "readAloud.stop",
    "readAloud.progress",
    "readAloud.done",
    "readAloud.current",
    "annotation.setTool",
    "annotation.getTool",
    "annotation.press",
    "annotation.recolor",
    "annotation.setColor",
    "annotation.setWidth",
    "annotation.setStamp",
    "annotation.setOptions",
    "annotation.getOptions",
    "annotation.mark",
    "annotation.list",
    "annotation.remove",
    "annotation.undo",
    "annotation.redo",
    "annotation.clear",
    "annotation.getPages",
    "annotation.removePage",
    "annotation.movePage",
    "annotation.rotatePage",
    "annotation.insertPage",
    "annotation.getAnnotations",
    "editing.enable",
    "editing.disable",
    "editing.isEnabled",
    "editing.isEditable",
    "editing.setFramePrompt",
    "editing.scope",
    "editing.supports",
    "editing.formats",
    "editing.documentColors",
    "editing.format",
    "editing.toggle",
    "editing.shiftIndent",
    "editing.undo",
    "editing.redo",
    "editing.getOperations",
    "editing.committed",
    "editing.loadFormulas",
    "editing.setSheetOptions",
    "editing.getSheetOptions",
    "editing.insertRows",
    "editing.deleteRows",
    "editing.insertColumns",
    "editing.deleteColumns",
    "editing.sheetNames",
    "editing.insertSheet",
    "editing.removeSheet",
    "editing.moveSheet",
    "editing.slideLayouts",
    "editing.currentSlide",
    "editing.insertSlide",
    "editing.removeSlide",
    "editing.moveSlide",
    "editing.insertTextBox",
    "editing.insertImage",
    "editing.setTool",
    "editing.getTool",
    "editing.setPen",
    "editing.insertComment",
    "editing.insertTable",
    "editing.removeTable",
    "editing.insertTableRow",
    "editing.removeTableRow",
    "editing.insertTableColumn",
    "editing.removeTableColumn",
    // without a `submit`, which no message carries, `connect` streams through
    // the callbacks
    "editing.connect",
    "editing.disconnect",
    "editing.isConnected",
    "editing.receive",
    "editing.revision",
    "editing.peers",
    "editing.follow",
  ];

  function run(call, args) {
    if (calls.indexOf(call) < 0) {
      throw new Error("no such call: " + call);
    }
    var path = call.split(".");
    var method = path.pop();
    var owner = path.length === 0 ? odr : odr[path[0]];
    if (!owner || typeof owner[method] !== "function") {
      throw new Error("not in this page: " + call);
    }
    return owner[method].apply(owner, Array.isArray(args) ? args : []);
  }

  // `{call, args, id}` in, and for one with an `id`, an `answer` out with the
  // `value` or the `error`.
  function called(event) {
    if (event.source !== window.parent || event.origin !== origin) {
      return;
    }
    var message = event.data;
    if (!message || typeof message.call !== "string") {
      return;
    }
    function answer(detail) {
      if (message.id !== undefined) {
        detail.id = message.id;
        post({ type: "answer", detail: detail });
      }
    }
    new Promise(function (resolve) {
      resolve(run(message.call, message.args));
    })
      .then(function (value) {
        answer({ value: value === undefined ? null : value });
      })
      .catch(function (error) {
        var text = String((error && error.message) || error);
        if (message.id === undefined) {
          console.warn("odr: " + message.call + ": " + text);
        }
        answer({ error: text });
      });
  }

  if (origin !== null) {
    window.addEventListener("message", called);
  } else if (typeof odr.hostOrigin === "string" && window.parent !== window) {
    console.warn("odr: not an origin, so no calls: " + odr.hostOrigin);
  }

  // a page opened outside the host keeps the callbacks it has
  var send = handler() || (origin !== null ? post : null);
  if (send === null) {
    return;
  }

  function forward(type) {
    return function (detail) {
      send({ type: type, detail: detail === undefined ? null : detail });
    };
  }

  odr.onEditModeChange = forward("editModeChange");
  odr.onEditChange = forward("editChange");
  odr.onEditRefused = forward("editRefused");
  odr.onCellsStale = forward("cellsStale");
  odr.onSelectionChange = forward("selectionChange");
  odr.onAnnotationChange = forward("annotationChange");
  odr.onAnnotationRefused = forward("annotationRefused");
  odr.onAnnotationToolChange = forward("annotationToolChange");
  odr.onSearchChange = forward("searchChange");
  odr.onPageChange = forward("pageChange");
  odr.onPaginationChange = forward("paginationChange");
  odr.onTextScaleChange = forward("textScaleChange");
  odr.onChunksLoaded = forward("chunksLoaded");
  odr.onPrintReady = forward("printReady");
  odr.onPositionReached = forward("positionReached");
  odr.onReady = forward("ready");
  odr.onTransaction = forward("transaction");
  odr.onPresence = forward("presence");
  odr.onReadAloud = forward("readAloud");
  odr.onPresentationChange = forward("presentationChange");
  odr.onError = function (code, message) {
    send({ type: "error", detail: { code: code, message: message } });
  };
  odr.onZoomChange = function (zoom, followsFit) {
    send({
      type: "zoomChange",
      detail: { zoom: zoom, followsFit: followsFit },
    });
  };
})();
