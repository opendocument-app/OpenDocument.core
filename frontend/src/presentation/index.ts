import { define } from "../lifecycle.ts";
import { Presentation } from "./presentation.ts";

define({
  name: "presentation",
  install(context) {
    // the column of slides, which a text and a drawing have too
    const slides = context.find(":scope>.odr-pages:not([data-odr-pagination])");
    if (slides !== null && !context.root.hasAttribute("data-odr-drawing")) {
      new Presentation(context).start();
    }
  },
});
