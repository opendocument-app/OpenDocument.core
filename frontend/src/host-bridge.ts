// `HtmlConfig::host_message_handler`: every `odr.on*` callback as one JSON
// `{type, detail}` string. Last in the body, so it replaces the defaults.
// `HtmlConfig::host_origin`: the same to the page around this frame, which
// also calls the API of this page (`editing.md` decision 2).

import type { Odr } from "../page-api";
import { Installed } from "./lifecycle.ts";
import { define } from "./odr.ts";
import type { Page } from "./odr.ts";

type Methods = Record<string, (...args: unknown[]) => unknown>;

/// The names of the functions of `T`, after `Prefix`.
type FunctionsOf<T, Prefix extends string> = {
  [K in keyof T & string]: K extends `on${Capitalize<string>}`
    ? never
    : NonNullable<T[K]> extends (...args: never[]) => unknown
      ? `${Prefix}${K}`
      : never;
}[keyof T & string];

type Call =
  | FunctionsOf<Odr, "">
  | {
      [K in keyof Odr & string]: NonNullable<Odr[K]> extends (
        ...args: never[]
      ) => unknown
        ? never
        : FunctionsOf<NonNullable<Odr[K]>, `${K}.`>;
    }[keyof Odr & string];

interface HostMessage {
  type: string;
  detail: unknown;
}

interface HostCall {
  call: string;
  args?: unknown;
  id?: unknown;
}

interface Answer {
  id?: unknown;
  value?: unknown;
  error?: string;
}

// What the host may call: what takes and answers JSON. Not what takes a
// function or an element, nor what the scripts of the page share.
const calls: Call[] = [
  "getCapabilities",
  "getActivity",
  "setLinksToHost",
  "focusEntry",
  "getZoom",
  "isZoomFitted",
  "setZoom",
  "adjustZoom",
  "resetZoom",
  "setPointerZoom",
  "setColorScheme",
  "getTextScale",
  "setTextScale",
  "getPageCount",
  "getPages",
  "getPageRect",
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
  "annotation.copyPage",
  "annotation.insertPages",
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
  "editing.takeOperations",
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
  "editing.usualSlideLayout",
  "editing.currentSlide",
  "editing.hasCaret",
  "editing.insertSlide",
  "editing.removeSlide",
  "editing.moveSlide",
  "editing.insertTextBox",
  "editing.paste",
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

/// Of the page's own document only, as a page has one host.
class HostBridge extends Installed {
  // null for none
  private origin: string | null = null;
  // a page opened outside the host keeps the callbacks it has
  private send: ((message: HostMessage) => void) | null = null;

  start() {
    this.origin = this.statedOrigin();
    if (this.origin !== null) {
      this.context.listen(window, "message", this.called);
    } else if (
      typeof this.api.hostOrigin === "string" &&
      window.parent !== window
    ) {
      console.warn(`odr: not an origin, so no calls: ${this.api.hostOrigin}`);
    }
    this.send = this.handler() ?? (this.origin !== null ? this.post : null);
    if (this.send !== null) {
      this.forwardAll();
    }
  }

  // The origin the page around this frame must have. `*` and `null` are no
  // origin: either would answer any page.
  private statedOrigin() {
    if (typeof this.api.hostOrigin !== "string" || window.parent === window) {
      return null;
    }
    try {
      const origin = new URL(this.api.hostOrigin).origin;
      return origin === "null" ? null : origin;
    } catch {
      return null;
    }
  }

  private readonly post = (message: HostMessage) => {
    window.parent.postMessage(JSON.stringify(message), this.origin!);
  };

  private handler() {
    if (typeof this.api.hostMessageHandler !== "string") {
      return null;
    }
    // called on its parent: a WebKit `postMessage` throws without its handler
    const path = this.api.hostMessageHandler.split(".");
    const method = path.pop()!;
    let target: unknown = window;
    for (let i = 0; i < path.length && target; ++i) {
      target = (target as Record<string, unknown>)[path[i]];
    }
    if (!target || typeof (target as Methods)[method] !== "function") {
      return null;
    }
    // a string, because an Android `addJavascriptInterface` method takes no
    // object
    return (message: HostMessage) => {
      (target as Methods)[method](JSON.stringify(message));
    };
  }

  private run(call: string, args: unknown) {
    if (!calls.includes(call as Call)) {
      throw new Error(`no such call: ${call}`);
    }
    const path = call.split(".");
    const method = path.pop()!;
    const owner: unknown =
      path.length === 0 ? this.api : this.api[path[0] as keyof Odr];
    if (!owner || typeof (owner as Methods)[method] !== "function") {
      throw new Error(`not in this page: ${call}`);
    }
    return (owner as Methods)[method].apply(
      owner,
      Array.isArray(args) ? args : [],
    );
  }

  // `{call, args, id}` in, and for one with an `id`, an `answer` out with the
  // `value` or the `error`.
  private readonly called = (event: MessageEvent) => {
    if (event.source !== window.parent || event.origin !== this.origin) {
      return;
    }
    const message: HostCall | null = event.data;
    if (!message || typeof message.call !== "string") {
      return;
    }
    const answer = (detail: Answer) => {
      if (message.id !== undefined) {
        detail.id = message.id;
        this.post({ type: "answer", detail });
      }
    };
    new Promise((resolve) => {
      resolve(this.run(message.call, message.args));
    })
      .then((value) => {
        answer({ value: value === undefined ? null : value });
      })
      .catch((error) => {
        const text = String(error?.message || error);
        if (message.id === undefined) {
          console.warn(`odr: ${message.call}: ${text}`);
        }
        answer({ error: text });
      });
  };

  /// Replaces every callback until the document ends.
  private forwardAll() {
    const send = this.send!;
    const odr = this.api;
    const before = { ...odr };
    function forward(type: string) {
      return (detail: unknown) => {
        send({ type, detail: detail === undefined ? null : detail });
      };
    }

    odr.onEditModeChange = forward("editModeChange");
    odr.onEditChange = forward("editChange");
    odr.onEditRefused = forward("editRefused");
    odr.onCellsStale = forward("cellsStale");
    odr.onSelectionChange = forward("selectionChange");
    odr.onDrawingToolChange = forward("drawingToolChange");
    odr.onAnnotationChange = forward("annotationChange");
    odr.onAnnotationRefused = forward("annotationRefused");
    odr.onAnnotationToolChange = forward("annotationToolChange");
    odr.onSearchChange = forward("searchChange");
    odr.onPageChange = forward("pageChange");
    odr.onPaginationChange = forward("paginationChange");
    odr.onTextScaleChange = forward("textScaleChange");
    odr.onChunksLoaded = forward("chunksLoaded");
    odr.onPrintReady = forward("printReady");
    odr.onLinkPress = forward("linkPress");
    odr.onPositionReached = forward("positionReached");
    odr.onReady = forward("ready");
    odr.onTransaction = forward("transaction");
    odr.onPresence = forward("presence");
    odr.onReadAloud = forward("readAloud");
    odr.onPresentationChange = forward("presentationChange");
    odr.onError = (code, message) => {
      send({ type: "error", detail: { code, message } });
    };
    odr.onZoomChange = (zoom, followsFit) => {
      send({
        type: "zoomChange",
        detail: { zoom, followsFit },
      });
    };

    const forwarded = { ...odr };
    this.context.own(() => {
      (Object.keys(forwarded) as (keyof Page)[]).forEach((name) => {
        const replaced = forwarded[name] !== before[name];
        // one the host set since stays
        if (replaced && odr[name] === forwarded[name]) {
          Object.assign(odr, { [name]: before[name] });
        }
      });
    });
  }
}

define({
  name: "host-bridge",
  install(context) {
    if (context.whole) {
      new HostBridge(context).start();
    }
  },
});
