import { define } from "../lifecycle.ts";
import { WorkbookEditor } from "./workbook-editor.ts";

define({
  name: "sheet-editor",
  install(context) {
    if (context.find(".odr-sheet") !== null) {
      new WorkbookEditor(context).start();
    }
  },
});
