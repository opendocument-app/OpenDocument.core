// What the page offers its host, and that it is ready.

import type {
  EditGesture,
  EditingCapabilities,
  PageCapabilities,
} from "../../page-api";
import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

const gestures: EditGesture[] = [
  "format",
  "toggle",
  "shiftIndent",
  "paste",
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

export class Capabilities extends Part<Viewport> {
  // once the scripts after this one have run
  private readonly ready = () => {
    this.context.emit("onReady", this.api.getCapabilities());
  };

  startReady() {
    if (document.readyState === "loading") {
      this.context.listen(document, "DOMContentLoaded", this.ready);
    } else {
      this.context.timeout(this.ready, 0);
    }
  }

  start() {
    // What this page offers, so a host shows no control it has no use for.
    // `editing` is null in a render without it; `editable` is false where the
    // document refuses edits. `gestures` names the calls of `odr.editing` that
    // the document takes, `formats` the keys of its `format`.
    this.api.getCapabilities = (): PageCapabilities => {
      const stated = this.owner.body.getAttribute("data-odr-editable");
      let editing: EditingCapabilities | null = null;
      if (this.api.editing && stated !== null) {
        editing = {
          editable: stated === "true",
          scope: this.api.editing.scope(),
          gestures: gestures.filter(this.api.editing.supports),
          documentGestures: gestures.filter(
            (name) => this.parts.editing?.supportsIn(name, "document") ?? false,
          ),
          formats: this.api.editing.formats(),
        };
      }
      return {
        editing,
        annotation: this.api.annotation !== undefined,
        // a text has them while it is paginated
        pages:
          this.owner.pageList.length > 0 ||
          (this.api.pagination?.getState().enabled ?? false),
        pagination: this.api.pagination !== undefined,
        presentation: this.api.presentation !== undefined,
        sheets: this.api.sheets !== undefined && this.api.sheets.length > 0,
        search: typeof this.api.search === "function",
        readAloud: this.api.readAloud !== undefined,
        textScale: typeof this.api.setTextScale === "function",
      };
    };
  }
}
