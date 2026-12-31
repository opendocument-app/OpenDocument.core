// Pasting: the text of a clipboard line by line, or its HTML with its
// formatting.

import type {
  Alignment,
  EditRefusedReason,
  PasteRequest,
} from "../../page-api";
import { holdsContent, pointIn, showsNothing } from "./caret.ts";
import type { Place, Span } from "./caret.ts";
import { readHtml, withoutPictures, withoutTables } from "./clipboard-html.ts";
import type {
  PastedBlock,
  PastedInline,
  PastedTable,
} from "./clipboard-html.ts";
import { followsField, precedesField } from "./edits.ts";
import { deepestFor, listOf } from "./lists.ts";
import type { ParagraphList } from "./lists.ts";
import type { Picture } from "./pictures.ts";
import type { ElementStep } from "./steps.ts";
import { alignOf, copyKey, setParagraphStyle } from "./styles.ts";
import type { TextKey, TextStyle } from "./styles.ts";
import { centimetres, hexOf, pixels, storable } from "./values.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

function collapsedAt(caret: Place): Span {
  return { start: caret, end: caret };
}

// 16cm, for a text that is not laid out itself, as in pages
const TEXT_WIDTH = 605;

/// Whether the paragraph of @p caret holds something on that side of it.
function holdsBeside(caret: Place, side: "before" | "after") {
  if (caret.run === null) {
    return side === "before" && !showsNothing(caret.paragraph);
  }
  const range = document.createRange();
  range.selectNodeContents(caret.paragraph);
  const point = pointIn({ run: caret.run, offset: caret.offset });
  if (side === "before") {
    range.setEnd(...point);
  } else {
    range.setStart(...point);
  }
  return holdsContent(range);
}

export class Pasting extends Part<TextEditor> {
  /// Puts @p request in place of what @p at covers. Answers why it refuses,
  /// null where it does not.
  paste(at: Span, request: PasteRequest): EditRefusedReason | null {
    const narrow = this.api.editing.scope() === "paragraph";
    const paragraph = at.start.paragraph;
    if (request.html && !narrow && paragraph.closest("x-annotation") === null) {
      const all = readHtml(request.html);
      const read = this.takesTable(paragraph) ? all : withoutTables(all);
      const blocks = this.takesPicture(paragraph)
        ? read
        : withoutPictures(read);
      const splits = blocks.length > 1 || blocks[0]?.kind === "table";
      if (
        blocks.length > 0 &&
        !(splits && (followsField(at.start) || precedesField(at.end)))
      ) {
        const caret = this.insertBlocks(at, blocks);
        if (caret === null) {
          return "range";
        }
        this.owner.edits.restore(caret);
        return null;
      }
      if (request.text === "") {
        return "unsupportedEdit";
      }
    }
    // several lines open paragraphs
    if (
      this.owner.model.outOfScope(at) ||
      (narrow && /[\r\n]/.test(request.text))
    ) {
      return "outOfScope";
    }
    return this.pasteText(at, request.text) ? null : "range";
  }

  /// The host's `odr.editing.paste`.
  readonly pasteRequest = (request: PasteRequest) => {
    this.owner.composition.finishComposition();
    return this.owner.model.withView(() => {
      this.owner.composition.recordWritten();
      this.owner.state.gesture += 1;
      const at = this.owner.caret.insertRange();
      let refused: EditRefusedReason | null;
      if (!this.api.editing.isEnabled()) {
        refused = "readOnly";
      } else if (typeof request.text !== "string") {
        refused = "unsupportedEdit";
      } else if (at === null || this.owner.caret.objectAt(at) !== null) {
        refused = "range";
      } else {
        refused = this.paste(at, request);
      }
      if (refused !== null) {
        this.owner.model.refuse(null, refused, at);
      }
      return refused === null;
    });
  };

  /// A paste is its lines: the first replaces the selection, each one after
  /// it opens a paragraph.
  private pasteText(at: Span, pasted: string) {
    const lines = storable(pasted).split(/\r\n|\r|\n/);
    // refused before anything changes
    if (
      lines.length > 1 &&
      ((lines[0] === "" && followsField(at.start)) ||
        // the first split puts the field at the head of the next line
        (lines.slice(1, -1).includes("") && precedesField(at.end)))
    ) {
      return false;
    }
    let caret = this.owner.edits.replaceRange(at, lines[0]);
    if (caret === null) {
      return false;
    }
    for (let i = 1; i < lines.length; ++i) {
      caret = this.owner.edits.splitAt(collapsedAt(caret));
      if (caret !== null && lines[i] !== "") {
        caret = this.owner.edits.replaceRange(collapsedAt(caret), lines[i]);
      }
      if (caret === null) {
        // the lines before this one stand; a host replays onto a fresh decode
        return false;
      }
    }
    this.owner.edits.restore(caret);
    return true;
  }

  /// As `insertTable`: only the body takes one.
  private takesTable(paragraph: Element) {
    return (
      this.owner.model.offers("data-odr-inserts", "table") &&
      listOf(paragraph) === null &&
      paragraph.closest("td, [data-odr-page], .odr-text-frame") === null
    );
  }

  /// A slide has pictures beside its text, not in it.
  private takesPicture(paragraph: Element) {
    return (
      this.owner.model.offers("data-odr-inserts", "picture") &&
      paragraph.closest("[data-odr-page]") === null
    );
  }

  /// The paragraph @p at starts in keeps its style where text stays before
  /// @p at, and what stays after it keeps its own.
  private insertBlocks(at: Span, blocks: PastedBlock[]): Place | null {
    let caret = this.owner.edits.replaceRange(at, "");
    if (caret === null) {
      return null;
    }
    const align = alignOf(caret.paragraph);
    const listed = listOf(caret.paragraph) !== null;
    const tail = holdsBeside(caret, "after");
    let head = holdsBeside(caret, "before");
    // whether the caret's paragraph waits for the next block
    let opened = true;
    for (let i = 0; i < blocks.length; ++i) {
      const block = blocks[i];
      if (!opened || (head && block.kind === "table")) {
        caret = this.owner.edits.splitAt(collapsedAt(caret));
        if (caret === null) {
          return null;
        }
        head = false;
      }
      const joins = tail && i === blocks.length - 1;
      const own = block.kind === "table" || joins ? null : block;
      if (!head) {
        this.formatParagraph(
          caret.paragraph,
          own === null ? null : own.list,
          own?.align ?? align,
          listed,
        );
      }
      opened = block.kind === "table";
      head = false;
      if (block.kind === "table") {
        if (!this.insertTable(caret.paragraph, block)) {
          return null;
        }
        continue;
      }
      caret = this.write(caret, block.inlines);
      if (caret === null) {
        return null;
      }
    }
    return caret;
  }

  /// Puts @p paragraph into @p list and aligns it. One without a list stays an
  /// item where the paste went into a list, which @p listed tells.
  private formatParagraph(
    paragraph: HTMLElement,
    list: ParagraphList | null,
    align: Alignment | null,
    listed: boolean,
  ) {
    if (
      align !== null &&
      align !== alignOf(paragraph) &&
      this.owner.model.offers("data-odr-formats", "align")
    ) {
      this.owner.history.perform(setParagraphStyle(paragraph, { align }));
    }
    const current = listOf(paragraph);
    if (list === null) {
      if (current !== null && !listed) {
        this.owner.history.perform(
          this.owner.listChanges.setParagraphList(paragraph, null),
        );
      }
      return;
    }
    const definition = this.owner.model.offers("data-odr-formats", "list")
      ? this.owner.lists.definitionFor(paragraph, list)
      : null;
    if (definition === null) {
      return;
    }
    const level = Math.min(
      list.level,
      deepestFor(paragraph, definition.style),
      definition.levels.length - 1,
    );
    if (current?.type !== list.type || current.level !== level) {
      this.owner.listGestures.enterList(paragraph, { type: list.type, level });
    }
  }

  private insertTable(before: HTMLElement, table: PastedTable) {
    const made = this.owner.history.perform(
      this.owner.tables.insertTableBefore(
        before,
        table.cells.length,
        table.cells[0].length,
      ),
    );
    const paragraphs = Array.from(
      made.element.querySelectorAll<HTMLElement>("x-p"),
    );
    const columns = table.cells[0].length;
    return paragraphs.every((paragraph, index) => {
      const row = table.cells[Math.floor(index / columns)];
      const start = { paragraph, run: null, offset: 0 };
      return (
        this.insertBlocks(collapsedAt(start), row[index % columns]) !== null
      );
    });
  }

  private write(caret: Place, inlines: PastedInline[]) {
    let at: Place | null = caret;
    for (const inline of inlines) {
      if (inline.kind === "text") {
        at = this.writeText(at, inline.text, inline.style);
      } else if (inline.kind === "break") {
        at = this.owner.edits.breakLineAt(collapsedAt(at));
      } else {
        at = this.writePicture(at, inline.picture);
      }
      if (at === null) {
        return null;
      }
    }
    return at;
  }

  private writeText(
    caret: Place,
    text: string,
    style: TextStyle,
  ): Place | null {
    let run = caret.run;
    let after: Place | null;
    if (
      run !== null &&
      (run.textContent === "" || this.changeOf(run, style) === null)
    ) {
      after = this.owner.edits.replaceRange(collapsedAt(caret), text);
    } else {
      after = this.owner.edits.insertAt(
        collapsedAt(caret),
        (anchor, where): ElementStep => {
          const step =
            where === "parent"
              ? this.owner.steps.appendRun(anchor, text)
              : this.owner.steps.insertRun(anchor, where, text);
          run = step.run;
          return {
            element: step.run,
            ops: step.ops,
            apply: step.apply,
            revert: step.revert,
          };
        },
      );
      if (after !== null) {
        after = { run, offset: text.length, paragraph: caret.paragraph };
      }
    }
    const change = after === null ? null : this.changeOf(run!, style);
    if (change !== null) {
      this.owner.history.perform(this.owner.styles.setRunStyle(run!, change));
    }
    return after;
  }

  /// What makes @p run show @p style, null for nothing. A colour the source
  /// does not state is automatic.
  private changeOf(run: HTMLElement, style: TextStyle) {
    const shown = this.owner.styles.styleOf(run) as TextStyle;
    const change: TextStyle = {};
    for (const key of Object.keys(style) as TextKey[]) {
      if (
        shown[key] !== style[key] &&
        this.owner.model.offers("data-odr-formats", key)
      ) {
        copyKey(change, style, key);
      }
    }
    if (
      style.color === undefined &&
      hexOf(run.style.color) !== null &&
      this.owner.model.offers("data-odr-formats", "color")
    ) {
      change.color = null;
    }
    return Object.keys(change).length === 0 ? null : change;
  }

  /// Puts in @p picture, no wider than the text.
  private writePicture(caret: Place, picture: Picture) {
    const width = pixels(picture.width, 0);
    const room =
      parseFloat(getComputedStyle(caret.paragraph).width) || TEXT_WIDTH;
    const scale = Math.min(room / width, 1);
    const fitting: Picture = {
      ...picture,
      width: centimetres(width * scale),
      height: centimetres(pixels(picture.height, 0) * scale),
    };
    return this.owner.edits.insertAt(collapsedAt(caret), (anchor, where) =>
      this.owner.pictures.insertImage(anchor, where, fitting),
    );
  }
}
