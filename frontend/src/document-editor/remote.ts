// The edits of the other participants.

import type { Op, Stroke } from "../odr.ts";
import type { ElementId } from "../../page-api";
import type { Note } from "./comments.ts";
import type { Box } from "./frames.ts";
import { paragraphAfter } from "./model.ts";
import type { Picture } from "./pictures.ts";
import type { Step } from "./steps.ts";
import { setParagraphStyle } from "./styles.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

function attached(element: HTMLElement) {
  if (element.parentNode === null) {
    throw new Error("the page took that element away already");
  }
  return element;
}

export class Remote extends Part<TextEditor> {
  /// The step that applies another participant's @p op to this page. Throws
  /// if the page lacks an element the op names.
  private remoteStep(op: Op): Step | null {
    switch (op.op) {
      case "setText":
        return this.owner.steps.setRunText(
          this.checkedRun(op.id, 0, op.from, op.from),
          op.text,
        );
      case "insertText":
      case "deleteText": {
        const at = op.offset;
        const run = this.checkedRun(
          op.id,
          at,
          op.op === "deleteText" ? op.text : "",
          null,
        );
        const text = run.textContent;
        return this.owner.steps.setRunText(
          run,
          op.op === "insertText"
            ? text.slice(0, at) + op.text + text.slice(at)
            : text.slice(0, at) + text.slice(at + op.text.length),
        );
      }
      case "insertRun":
        if (op.parent !== undefined) {
          return this.owner.steps.appendRun(
            this.owner.removed.byId(op.parent),
            op.text,
            op.id,
          );
        }
        return op.after !== undefined
          ? this.owner.steps.insertRun(
              this.owner.removed.byId(op.after),
              "after",
              op.text,
              op.id,
            )
          : this.owner.steps.insertRun(
              this.owner.removed.byId(op.before),
              "before",
              op.text,
              op.id,
            );
      case "insertLineBreak":
        if (op.parent !== undefined) {
          return this.owner.steps.insertLineBreak(
            this.owner.removed.byId(op.parent),
            "parent",
            op.id,
          );
        }
        return op.after !== undefined
          ? this.owner.steps.insertLineBreak(
              this.owner.removed.byId(op.after),
              "after",
              op.id,
            )
          : this.owner.steps.insertLineBreak(
              this.owner.removed.byId(op.before),
              "before",
              op.id,
            );
      case "insertTable":
        return this.owner.tables.insertTableBefore(
          this.owner.removed.byId(op.before),
          op.rows,
          op.columns,
          op.id,
          op.paragraphs,
        );
      case "insertRows":
      case "insertColumns":
      case "deleteRows":
      case "deleteColumns":
        return this.owner.tables.remoteTableStep(op);
      case "insertStroke":
        return this.owner.strokes.insertStroke(
          op.page === undefined
            ? this.owner.removed.byId(op.paragraph)
            : this.pageById(op.page),
          op as Op & Stroke,
          op.id,
        );
      case "insertImage":
        if (op.page !== undefined) {
          return this.owner.pictures.placeImage(
            this.pageById(op.page),
            op as Op & Picture,
            op.id,
          );
        }
        if (op.parent !== undefined) {
          return this.owner.pictures.insertImage(
            this.owner.removed.byId(op.parent),
            "parent",
            op as Op & Picture,
            op.id,
          );
        }
        return op.after !== undefined
          ? this.owner.pictures.insertImage(
              this.owner.removed.byId(op.after),
              "after",
              op as Op & Picture,
              op.id,
            )
          : this.owner.pictures.insertImage(
              this.owner.removed.byId(op.before),
              "before",
              op as Op & Picture,
              op.id,
            );
      case "insertAnnotation":
        if (op.parent !== undefined) {
          return this.owner.comments.insertAnnotation(
            this.owner.removed.byId(op.parent),
            "parent",
            op as Op & Note,
            op.id,
          );
        }
        return op.after !== undefined
          ? this.owner.comments.insertAnnotation(
              this.owner.removed.byId(op.after),
              "after",
              op as Op & Note,
              op.id,
            )
          : this.owner.comments.insertAnnotation(
              this.owner.removed.byId(op.before),
              "before",
              op as Op & Note,
              op.id,
            );
      case "removeElement":
        return this.owner.removed.removeElement(
          attached(this.owner.removed.byId(op.id)),
        );
      case "restoreElement":
        return this.owner.removed.restoreStep(op.id);
      case "insertParagraph":
        return this.owner.paragraphs.insertParagraph(
          this.owner.removed.byId(op.after),
          op.id,
        );
      case "splitParagraph": {
        const paragraph = this.owner.removed.byId(op.paragraph);
        const after =
          op.after === undefined ? null : this.owner.removed.byId(op.after);
        const back = this.owner.removed.removed.get(String(op.id));
        return back === undefined
          ? this.owner.paragraphs.splitParagraph(paragraph, after, op.id)
          : this.owner.paragraphs.unmergeParagraph(paragraph, after, back);
      }
      case "mergeParagraph": {
        const merged = this.owner.removed.byId(op.paragraph);
        const next = this.owner.removed.byId(op.next);
        if (paragraphAfter(merged) !== next) {
          throw new Error(`element ${op.next} does not follow`);
        }
        return this.owner.paragraphs.mergeParagraph(merged);
      }
      case "insertSlide":
        return this.owner.slides.slideInsertion(op.index, op.layout, op);
      case "removeSlide":
        return this.owner.slides.slideRemoval(attached(this.pageById(op.page)));
      case "moveSlide":
        return this.owner.slides.slideMove(
          attached(this.pageById(op.page)),
          op.index,
        );
      case "insertTextBox":
        return this.owner.slides.textBoxInsertion(
          this.pageById(op.page),
          op as Op & Box,
          op,
        );
      case "setTextStyle":
        return this.owner.styles.setRunStyle(
          this.owner.removed.byId(op.id),
          op.style,
        );
      case "setParagraphStyle":
        return setParagraphStyle(this.owner.removed.byId(op.id), op.style);
      case "setFrameBox":
        return this.owner.frames.setFrameBox(
          this.owner.removed.byId(op.id),
          op.box,
        );
      case "setParagraphList": {
        const listing = this.owner.listChanges.setParagraphList(
          this.owner.removed.byId(op.id),
          op.list,
        );
        if (listing === null) {
          throw new Error(`paragraph ${op.id} cannot take that list`);
        }
        return listing;
      }
      case "setListStart": {
        const restart = this.owner.listChanges.setListStart(
          this.owner.removed.byId(op.id),
          op.start,
        );
        if (restart === null) {
          throw new Error(`paragraph ${op.id} cannot restart`);
        }
        return restart;
      }
      case "setListLabel": {
        const relabel = this.owner.listChanges.setListLabel(
          this.owner.removed.byId(op.id),
          op.label,
        );
        if (relabel === null) {
          throw new Error(`paragraph ${op.id} cannot take that label`);
        }
        return relabel;
      }
      default:
        throw new Error(`no view of ${op.op}`);
    }
  }

  /// The run @p id, checked to hold @p expected at @p offset, and to be
  /// exactly @p whole unless that is null. A page that differs from the
  /// session must not apply an edit made on text it does not show.
  private checkedRun(
    id: ElementId,
    offset: number,
    expected: string,
    whole: string | null,
  ) {
    const run = this.owner.removed.byId(id);
    const text = run.textContent;
    if (
      (whole !== null && text !== whole) ||
      offset > text.length ||
      text.slice(offset, offset + expected.length) !== expected
    ) {
      throw new Error(`run ${id} does not hold what the op replaces`);
    }
    return run;
  }

  /// The slide or drawing page of id @p id.
  private pageById(id: ElementId) {
    const page =
      this.context.find<HTMLElement>(`[data-odr-page="${id}"]`) ||
      this.owner.removed.removed.get(String(id));
    if (page === undefined || !page.hasAttribute("data-odr-page")) {
      throw new Error(`no page ${id}`);
    }
    return page;
  }

  /// Applies another participant's transaction to the page, whole or not at
  /// all. The page's own undo history ends there.
  readonly applyRemote = (ops: Op[]): boolean => {
    this.owner.marks.dropPending();
    // its offset may not hold any more
    this.owner.state.composedMark = null;
    return this.owner.model.withView(() => {
      const applied: Step[] = [];
      try {
        for (let i = 0; i < ops.length; ++i) {
          const step = this.remoteStep(ops[i]);
          if (step !== null) {
            step.apply();
            applied.push(step);
          }
        }
      } catch (error) {
        for (let j = applied.length - 1; j >= 0; --j) {
          applied[j].revert();
        }
        return false;
      }
      this.owner.history.done.length = 0;
      this.owner.history.undone.length = 0;
      this.owner.frames.markFrames();
      return true;
    });
  };
}
