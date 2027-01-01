// The steps on runs, their text and the line breaks beside them.

import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import { offsetInRun } from "./caret.ts";
import { texts } from "./coalesce.ts";
import { idOf, refreshLineBox, shellCopy } from "./model.ts";
import { insertedBeside } from "./steps.ts";
import type { ElementStep, Side, Step, Where } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

/// Takes what a search marked out of @p run, whose text is one node then. An
/// end of the selection in it stays where it is.
function joinText(run: HTMLElement) {
  const node = document.createTextNode(run.textContent);
  const selection = window.getSelection()!;
  const moved = (at: Node | null, offset: number): [Node | null, number] =>
    run.contains(at) ? [node, offsetInRun(run, at!, offset)] : [at, offset];
  const anchor = moved(selection.anchorNode, selection.anchorOffset);
  const focus = moved(selection.focusNode, selection.focusOffset);
  run.textContent = "";
  run.appendChild(node);
  if (anchor[0] === node || focus[0] === node) {
    const focused = document.activeElement as HTMLElement | null;
    selection.setBaseAndExtent(anchor[0]!, anchor[1], focus[0]!, focus[1]);
    // Chrome focuses what the selection is in
    if (focused !== document.activeElement) {
      focused?.focus({ preventScroll: true });
    }
  }
  return node;
}

/// Writes @p text in place of @p deleted at @p offset of @p run. The browser
/// moves a caret beside it along, which a new text node would lose.
function replaceText(
  run: HTMLElement,
  offset: number,
  deleted: string,
  text: string,
) {
  const first = run.firstChild;
  const node =
    first instanceof Text && first === run.lastChild ? first : joinText(run);
  node.replaceData(offset, deleted.length, text);
}

export class RunSteps extends Part<DocumentEditor> {
  /// The `deleteText` and `insertText` that turn @p before into @p after in
  /// run @p id.
  textOps(id: ElementId, before: string, after: string) {
    const ops: Op[] = [];
    const difference = this.parts.editing.textDifference(before, after);
    const offset = difference.offset;
    if (difference.deleted !== "") {
      ops.push({
        op: "deleteText",
        id,
        offset,
        text: difference.deleted,
      });
    }
    if (difference.inserted !== "") {
      ops.push({
        op: "insertText",
        id,
        offset,
        text: difference.inserted,
      });
    }
    ops.forEach((op) => {
      texts.set(op, { before, after });
    });
    return ops;
  }

  setRunText(run: HTMLElement, text: string): Step | null {
    const before = run.textContent;
    if (text === before) {
      return null; // an edit that changes nothing is not an operation
    }
    const change = this.parts.editing.textDifference(before, text);
    return {
      ops: this.textOps(idOf(run), before, text),
      apply() {
        replaceText(run, change.offset, change.deleted, change.inserted);
      },
      revert() {
        replaceText(run, change.offset, change.inserted, change.deleted);
      },
    };
  }

  /// A run beside @p anchor, cloned from it so it lands in the same parent -
  /// which is what gives it the same style on replay.
  /// @p given is the id another participant created it under; else a fresh
  /// one. The same holds for every builder that creates.
  insertRun(
    anchor: HTMLElement,
    where: Side,
    text: string,
    given?: ElementId,
  ): ElementStep {
    const id = given ?? this.owner.model.mint();
    const run = shellCopy(anchor, id);
    run.textContent = text;
    const op: Op = { op: "insertRun", text, id };
    op[where] = idOf(anchor);
    return {
      element: run,
      ops: [op],
      apply() {
        anchor.parentNode!.insertBefore(
          run,
          where === "after" ? anchor.nextSibling : anchor,
        );
      },
      revert() {
        run.parentNode!.removeChild(run);
      },
    };
  }

  /// The first run of a paragraph that holds none: what a reader types into
  /// after Enter.
  appendRun(
    paragraph: HTMLElement,
    text: string,
    given?: ElementId,
  ): ElementStep {
    const id = given ?? this.owner.model.mint();
    const run = document.createElement("x-s");
    run.setAttribute("data-odr-id", String(id));
    run.textContent = text;
    return {
      element: run,
      ops: [{ op: "insertRun", parent: idOf(paragraph), text, id }],
      apply() {
        // ahead of the line box, which is the paragraph's last child
        paragraph.insertBefore(run, paragraph.lastChild);
        refreshLineBox(paragraph);
      },
      revert() {
        paragraph.removeChild(run);
        refreshLineBox(paragraph);
      },
    };
  }

  /// A line break beside the run @p anchor, or last in the paragraph
  /// @p anchor where @p where is `"parent"`. The empty `x-s` after the `<br>`
  /// is what the renderer writes for the style of the line it opens.
  readonly insertLineBreak = (
    anchor: HTMLElement,
    where: Where,
    given?: ElementId,
  ): ElementStep => {
    const id = given ?? this.owner.model.mint();
    const lineBreak = document.createElement("br");
    lineBreak.setAttribute("data-odr-id", String(id));
    const styled = document.createElement("x-s");
    if (where !== "parent" && anchor.hasAttribute("style")) {
      styled.setAttribute("style", anchor.getAttribute("style")!);
    }
    return insertedBeside(anchor, where, { op: "insertLineBreak", id }, [
      lineBreak,
      styled,
    ]);
  };
}
