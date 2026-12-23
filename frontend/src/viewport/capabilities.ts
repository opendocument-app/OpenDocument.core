// What the page offers its host, and that it is ready.

import type {
  EditGesture,
  EditingCapabilities,
  PageCapabilities,
} from "../../page-api";
import { odr } from "../odr.ts";
import { body, pageList } from "./dom.ts";

const gestures: EditGesture[] = [
  "format",
  "toggle",
  "shiftIndent",
  "insertTextBox",
  "insertImage",
  "setTool",
  "insertComment",
  "insertTable",
  "removeTable",
  "insertTableRow",
  "removeTableRow",
  "insertTableColumn",
  "removeTableColumn",
  "insertSlide",
  "removeSlide",
  "moveSlide",
  "insertRows",
  "deleteRows",
  "insertColumns",
  "deleteColumns",
  "insertSheet",
  "removeSheet",
  "moveSheet",
];

// What this page offers, so a host shows no control it has no use for.
// `editing` is null in a render without it; `editable` is false where the
// document refuses edits. `gestures` names the calls of `odr.editing` that
// the document takes, `formats` the keys of its `format`.
odr.getCapabilities = function (): PageCapabilities {
  const stated = body.getAttribute("data-odr-editable");
  let editing: EditingCapabilities | null = null;
  if (odr.editing && stated !== null) {
    editing = {
      editable: stated === "true",
      scope: odr.editing.scope(),
      gestures: gestures.filter(odr.editing.supports),
      formats: odr.editing.formats(),
    };
  }
  return {
    editing,
    annotation: odr.annotation !== undefined,
    // a text has them while it is paginated
    pages:
      pageList.length > 0 ||
      (odr.pagination !== undefined && odr.pagination.getState().enabled),
    pagination: odr.pagination !== undefined,
    presentation: odr.presentation !== undefined,
    sheets: odr.sheets !== undefined && odr.sheets.length > 0,
    search: typeof odr.search === "function",
    readAloud: odr.readAloud !== undefined,
    textScale: typeof odr.setTextScale === "function",
  };
};

// once the scripts after this one have run
function ready() {
  if (typeof odr.onReady === "function") {
    odr.onReady(odr.getCapabilities());
  }
}

export function startReady() {
  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", ready);
  } else {
    setTimeout(ready, 0);
  }
}
