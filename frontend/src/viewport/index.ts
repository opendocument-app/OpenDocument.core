import { define } from "../odr.ts";
import { Viewport } from "./viewport.ts";

define({
  name: "viewport",
  install(context) {
    new Viewport(context).start();
  },
});
