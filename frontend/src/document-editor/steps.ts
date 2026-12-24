// The steps an edit is made of. A builder answers `{ops, apply, revert}`: what
// goes on the wire, and the two halves of doing it and taking it back.

import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import type { Place } from "./caret.ts";
import { texts } from "./coalesce.ts";
import {
  idOf,
  lineBoxOf,
  paragraphOf,
  refreshLineBox,
  shellCopy,
} from "./model.ts";
import type { StepSelection } from "./model.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

export interface Step {
  ops: Op[];
  apply(): void;
  revert(): void;
  /// The gesture it is part of. The log sets it.
  gesture?: number;
  selectionBefore?: StepSelection | null;
  selectionAfter?: StepSelection | null;
  /// Where undo puts the caret instead of `selectionBefore`.
  caretBefore?: Place;
}

interface RunStep extends Step {
  run: HTMLElement;
}

export interface ElementStep extends Step {
  element: HTMLElement;
}

export type Undo = () => void;

/// The side of its anchor an insert goes to; `"parent"` puts it last in that.
type Side = "before" | "after";

export type Where = Side | "parent";

/// Where a node sat.
export interface NodePlace {
  node: Node;
  parent: Node;
  next: Node | null;
}

export class Steps extends Part<TextEditor> {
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
    return {
      ops: this.textOps(idOf(run), before, text),
      apply() {
        run.textContent = text;
      },
      revert() {
        run.textContent = before;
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
  ): RunStep {
    const id = given === undefined ? this.owner.model.mint() : given;
    const run = shellCopy(anchor, id);
    run.textContent = text;
    const op: Op = { op: "insertRun", text, id };
    op[where] = idOf(anchor);
    return {
      run,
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
  appendRun(paragraph: HTMLElement, text: string, given?: ElementId): RunStep {
    const id = given === undefined ? this.owner.model.mint() : given;
    const run = document.createElement("x-s");
    run.setAttribute("data-odr-id", String(id));
    run.textContent = text;
    return {
      run,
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
    const id = given === undefined ? this.owner.model.mint() : given;
    const lineBreak = document.createElement("br");
    lineBreak.setAttribute("data-odr-id", String(id));
    const styled = document.createElement("x-s");
    if (where !== "parent" && anchor.hasAttribute("style")) {
      styled.setAttribute("style", anchor.getAttribute("style")!);
    }
    const paragraph = where === "parent" ? anchor : paragraphOf(anchor)!;
    const op: Op = { op: "insertLineBreak", id };
    op[where] = idOf(anchor);
    return {
      element: lineBreak,
      ops: [op],
      apply() {
        const parent = where === "parent" ? anchor : anchor.parentNode!;
        const before =
          where === "parent"
            ? lineBoxOf(anchor)
            : where === "after"
              ? anchor.nextSibling
              : anchor;
        parent.insertBefore(lineBreak, before);
        parent.insertBefore(styled, before);
        refreshLineBox(paragraph);
      },
      revert() {
        lineBreak.parentNode!.removeChild(lineBreak);
        styled.parentNode!.removeChild(styled);
        refreshLineBox(paragraph);
      },
    };
  };
}
