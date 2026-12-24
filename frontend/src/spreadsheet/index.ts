import { define } from "../odr.ts";
import { Sheets } from "./sheets.ts";

define({
  name: "spreadsheet",
  install(context) {
    if (context.find(".odr-sheet") !== null) {
      new Sheets(context).start();
    }
  },
});
