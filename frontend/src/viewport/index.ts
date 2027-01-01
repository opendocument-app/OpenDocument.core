import { define } from "../lifecycle.ts";
import { Viewport } from "./viewport.ts";

define({
  name: "viewport",
  install(context) {
    new Viewport(context).start();
  },
});
