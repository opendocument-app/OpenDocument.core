import { define } from "../odr.ts";
import { Fonts } from "./fonts.ts";

define({
  name: "fonts",
  install(context) {
    new Fonts(context).start();
  },
});
