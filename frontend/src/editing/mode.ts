// Whether the page can be edited, and whether it is being edited.

import { Part } from "../lifecycle.ts";
import type { Editing } from "./editing.ts";

export class Mode extends Part<Editing> {
  // An absent `data-odr-editable` is a render offering no editing, and answers
  // `readOnly` like a document that refuses one.
  readonly editable =
    this.context.root.getAttribute("data-odr-editable") === "true";

  editing = false;

  private modeChange(reason: "readOnly" | null) {
    const refused = reason ? this.owner.callbacks.refusal(reason) : null;
    this.owner.callbacks.fire("onEditModeChange", {
      editing: this.editing,
      editable: this.editable,
      reason: reason || null,
      code: refused ? refused.code : 0,
      message: refused ? refused.message : "",
    });
  }

  /// False where nothing on this page can be edited, with the reason on
  /// `onEditModeChange` - so a host can grey its button before a click.
  readonly enable = () => {
    if (!this.editable) {
      this.modeChange("readOnly");
      return false;
    }
    if (!this.editing) {
      this.editing = true;
      this.context.root.classList.add("odr-editing");
      this.owner.editors.tell("enable");
      this.modeChange(null);
    }
    return true;
  };

  readonly disable = () => {
    if (this.editing) {
      // while an editor still takes what is open
      this.owner.editors.tell("finish");
      this.editing = false;
      this.owner.pen.setTool(null);
      this.owner.editors.tell("disable");
      this.context.root.classList.remove("odr-editing");
      this.modeChange(null);
    }
  };
}
