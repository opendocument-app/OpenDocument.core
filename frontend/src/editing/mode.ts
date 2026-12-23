// Whether the page can be edited, and whether it is being edited.

import { tell } from "./editors.ts";
import { fire, refusal } from "./host.ts";
import { setTool } from "./pen.ts";

// An absent `data-odr-editable` is a render offering no editing, and answers
// `readOnly` like a document that refuses one.
export const editable =
  document.body.getAttribute("data-odr-editable") === "true";

export let editing = false;

function modeChange(reason: "readOnly" | null) {
  const refused = reason ? refusal(reason) : null;
  fire("onEditModeChange", {
    editing,
    editable,
    reason: reason || null,
    code: refused ? refused.code : 0,
    message: refused ? refused.message : "",
  });
}

/// False where nothing on this page can be edited, with the reason on
/// `onEditModeChange` - so a host can grey its button before a click.
export function enable() {
  if (!editable) {
    modeChange("readOnly");
    return false;
  }
  if (!editing) {
    editing = true;
    document.body.classList.add("odr-editing");
    tell("enable");
    modeChange(null);
  }
  return true;
}

export function disable() {
  if (editing) {
    // while an editor still takes what is open
    tell("finish");
    editing = false;
    setTool(null);
    tell("disable");
    document.body.classList.remove("odr-editing");
    modeChange(null);
  }
}
