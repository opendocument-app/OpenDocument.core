import { define } from "../odr.ts";
import { SheetEditing } from "./sheet-editing.ts";

define({
  name: "sheet-editor",
  install(context) {
    if (context.find(".odr-sheet") !== null) {
      new SheetEditing(context).start();
    }
  },
});
