import { define } from "../lifecycle.ts";
import { ReadAloud } from "./read-aloud.ts";

define({
  name: "read-aloud",
  install(context) {
    new ReadAloud(context).start();
  },
});
