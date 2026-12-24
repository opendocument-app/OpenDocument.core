import { define } from "../odr.ts";
import { Search } from "./search.ts";

define({
  name: "search",
  install(context) {
    new Search(context).start();
  },
});
