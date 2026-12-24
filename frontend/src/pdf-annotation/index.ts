import { define } from "../odr.ts";
import { Annotations } from "./annotations.ts";

define({
  name: "pdf-annotation",
  install(context) {
    new Annotations(context).start();
  },
});
