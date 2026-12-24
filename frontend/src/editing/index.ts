// The editing mode, and what is drawn over the text.
import { define } from "../odr.ts";
import { EditingMode } from "./editing.ts";
import "./highlight.ts";

define({
  name: "editing",
  install(context) {
    new EditingMode(context).start();
  },
});
