import { define } from "../lifecycle.ts";
import { Pagination } from "./pagination.ts";

define({
  name: "pagination",
  install(context) {
    if (context.parts.documentView && context.find("[data-odr-pagination]")) {
      new Pagination(context).start();
    }
  },
});
