import { define } from "../odr.ts";
import { TextEditor } from "./text-editor.ts";

// A view with no addressed page, paragraph or run is not this editor's: a
// sheet's editing is an overlay, and its cells state no id. A new document
// has one empty paragraph and no run, and a new drawing only its page.
const edited =
  ".odr-pages > [data-odr-page], x-p[data-odr-id], x-s[data-odr-id], " +
  "template.odr-text-box-template";

define({
  name: "document-editor",
  install(context) {
    if (context.find(edited) !== null) {
      new TextEditor(context).start();
    }
  },
});
