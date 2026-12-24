import { define } from "../odr.ts";
import { Pagination } from "./pagination.ts";

define({
  name: "pagination",
  install(context) {
    if (context.api.documentView && context.find("[data-odr-pagination]")) {
      new Pagination(context).start();
    }
  },
});
