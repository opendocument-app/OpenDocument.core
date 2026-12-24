// Comments.

import type { Op } from "../odr.ts";
import type { ElementId, InsertCommentRequest } from "../../page-api";
import { gapOf, holdsContent, paragraphsAt } from "./caret.ts";
import type { Span } from "./caret.ts";
import {
  idOf,
  lineBoxOf,
  paragraphOf,
  refreshLineBox,
  runsOf,
} from "./model.ts";
import type { ElementStep, Where } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

/// What a comment holds.
export interface Note {
  author?: string;
  date?: string;
  text?: string;
  /// The ids of its paragraph and run, where another participant named them.
  paragraph?: ElementId;
  run?: ElementId;
}

/// The caret after what @p at covers. An end at the start of a later
/// paragraph, as a triple click leaves it, covers none of that one.
function caretAfter(at: Span): Span {
  let end = at.end;
  const first = runsOf(end.paragraph)[0];
  const opens =
    first === undefined ||
    (end.run === first &&
      end.offset === 0 &&
      !holdsContent(gapOf(end.paragraph, null, first)));
  const paragraphs = opens ? paragraphsAt(at) : null;
  if (paragraphs !== null && paragraphs.length > 1) {
    // no run is the paragraph's end, past a picture that closes it
    end = {
      run: null,
      offset: 0,
      paragraph: paragraphs[paragraphs.length - 2],
    };
  }
  return { start: end, end };
}

export class Comments extends Part<TextEditor> {
  /// A comment of @p note (`{author, date, text}`), placed as
  /// `insertLineBreak` places a line break; marked up as the render marks one.
  insertAnnotation(
    anchor: HTMLElement,
    where: Where,
    note: Note,
    given?: ElementId,
  ): ElementStep {
    const id = given === undefined ? this.owner.model.mint() : given;
    const marker = document.createElement("x-annotation");
    marker.setAttribute("tabindex", "0");
    marker.setAttribute("contenteditable", "false");
    marker.setAttribute("aria-label", "comment");
    marker.setAttribute("data-odr-id", String(id));
    const aside = marker.appendChild(document.createElement("aside"));
    aside.setAttribute("contenteditable", "true");
    const date = /^\d{4}-\d\d-\d\dT\d\d:\d\d/.test(note.date || "")
      ? `${note.date!.slice(0, 10)} ${note.date!.slice(11, 16)}`
      : note.date || "";
    const head = [note.author || "", date].filter(Boolean).join(", ");
    if (head !== "") {
      const line = aside.appendChild(document.createElement("div"));
      line.className = "odr-annotation-head";
      line.setAttribute("contenteditable", "false");
      line.textContent = head;
    }
    // a local one names its paragraph and run, so its text edits at once;
    // another participant's has the names its op gave, if any
    const named = (name: ElementId | undefined) => {
      return name !== undefined
        ? name
        : given === undefined
          ? this.owner.model.mint()
          : null;
    };
    const text = aside.appendChild(document.createElement("x-p"));
    text.style.display = "block";
    const paragraphId = named(note.paragraph);
    if (paragraphId !== null) {
      text.setAttribute("data-odr-id", String(paragraphId));
    }
    let runId: ElementId | null = null;
    if (note.text) {
      runId = named(note.run);
      const run = text.appendChild(document.createElement("x-s"));
      if (runId !== null) {
        run.setAttribute("data-odr-id", String(runId));
      }
      run.textContent = note.text;
    }
    text.appendChild(document.createElement(note.text ? "wbr" : "br"));

    const paragraph = where === "parent" ? anchor : paragraphOf(anchor)!;
    const op: Op = {
      op: "insertAnnotation",
      id,
      author: note.author || "",
      date: note.date || "",
      text: note.text || "",
    };
    if (paragraphId !== null) {
      op.paragraph = paragraphId;
    }
    if (runId !== null) {
      op.run = runId;
    }
    op[where] = idOf(anchor);
    return {
      element: marker,
      ops: [op],
      apply() {
        const parent = where === "parent" ? anchor : anchor.parentNode!;
        const before =
          where === "parent"
            ? lineBoxOf(anchor)
            : where === "after"
              ? anchor.nextSibling
              : anchor;
        parent.insertBefore(marker, before);
        refreshLineBox(paragraph);
      },
      revert() {
        marker.parentNode!.removeChild(marker);
        refreshLineBox(paragraph);
      },
    };
  }

  /// A comment of @p request `{text, author}` at the caret, or after what is
  /// selected, dated now; text pages only.
  insertComment(request: InsertCommentRequest) {
    const detail = {};
    if (!this.owner.gestures.structureAllowed(detail, "comment")) {
      return false;
    }
    const text = request.text === undefined ? "" : request.text;
    const author = request.author === undefined ? "" : request.author;
    if (
      typeof text !== "string" ||
      typeof author !== "string" ||
      // one run, as the page names it
      /[\r\n\t]/.test(text) ||
      this.owner.model.selectedPage() !== null
    ) {
      this.parts.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    const at = this.owner.caret.rangeOf({});
    if (at === null || this.owner.model.outOfScope(at)) {
      this.owner.model.refuse(null, at === null ? "range" : "outOfScope", at);
      return false;
    }
    const note = {
      author,
      date: `${new Date().toISOString().slice(0, 19)}Z`,
      text,
    };
    this.owner.state.gesture += 1;
    const caret = this.owner.edits.insertAt(caretAfter(at), (anchor, where) =>
      this.insertAnnotation(anchor, where, note),
    );
    if (caret === null) {
      this.owner.model.refuse(null, "range", at);
      return false;
    }
    this.owner.edits.restore(caret);
    return true;
  }
}
