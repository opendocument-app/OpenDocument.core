// The editing mode, and what is drawn over the text.
import { define } from "../lifecycle.ts";
import { Editing } from "./editing.ts";
import "./session/remote-marks.ts";

define({
  name: "editing",
  install(context) {
    new Editing(context).start();
  },
});
