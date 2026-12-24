// The plain-text editor, which attaches to `odr.editing` like every other
// format's. See `docs/design/txt-editing.md`.

import { define } from "../odr.ts";
import { TextEditor } from "./text-editor.ts";

define({
  name: "text",
  install(context) {
    const textBody = context.find(".odr-text-body");
    if (textBody !== null) {
      new TextEditor(context, textBody).start();
    }
  },
});
