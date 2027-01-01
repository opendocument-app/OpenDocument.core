import { define } from "../lifecycle.ts";
import { Annotations } from "./annotations.ts";

define({
  name: "pdf-annotation",
  install(context) {
    // the column of a pdf, also without pages
    if (context.find(":scope>.d,[data-odr-space]") !== null) {
      new Annotations(context).start();
    }
  },
});
