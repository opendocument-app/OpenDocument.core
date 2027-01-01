// The plain-text editor, which attaches to `odr.editing` like every other
// format's. See `docs/design/txt-editing.md`.

import { define } from "../odr.ts";
import { PlainTextEditor } from "./plain-text-editor.ts";

define({
  name: "text",
  install(context) {
    const textBody = context.find(".odr-text-body");
    if (textBody !== null) {
      new PlainTextEditor(context, textBody).start();
    }
  },
});
