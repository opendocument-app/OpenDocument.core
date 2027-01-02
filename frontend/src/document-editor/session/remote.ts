// The edits of the other participants.

import type { Boundary, Op, Stroke } from "../../odr.ts";
import type { ElementId, TextSelection } from "../../../page-api";
import { selectUnfocused } from "../caret.ts";
import type { Note } from "../comments.ts";
import type { Box } from "../frames.ts";
import { paragraphAfter } from "../model.ts";
import type { Picture } from "../pictures.ts";
import type { Side, Step, Where } from "../steps.ts";
import { setParagraphStyle } from "../styles.ts";
import { Part } from "../../lifecycle.ts";
import type { DocumentEditor } from "../document-editor.ts";

function attached(element: HTMLElement) {
  if (element.parentNode === null) {
    throw new Error("the page took that element away already");
  }
  return element;
}

/// @p offset in @p node, or its end where that has become shorter.
function boundaryIn(node: Node, offset: number): Boundary {
  const length = node instanceof Text ? node.length : node.childNodes.length;
  return [node, Math.min(offset, length)];
}

export class Remote extends Part<DocumentEditor> {
  private get removed() {
    return this.owner.removed;
  }

  /// The step that applies another participant's @p op to this page. Throws
  /// if the page lacks an element the op names.
  private remoteStep(op: Op): Step | null {
    switch (op.op) {
      case "setText":
        return this.owner.runSteps.setRunText(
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
        return this.owner.runSteps.setRunText(
          run,
          op.op === "insertText"
            ? text.slice(0, at) + op.text + text.slice(at)
            : text.slice(0, at) + text.slice(at + op.text.length),
        );
      }
      case "insertRun":
        if (op.parent !== undefined) {
          return this.owner.runSteps.appendRun(
            this.removed.byId(op.parent),
            op.text,
            op.id,
          );
        }
        return this.owner.runSteps.insertRun(
          ...(this.anchorOf(op) as [HTMLElement, Side]),
          op.text,
          op.id,
        );
      case "insertLineBreak":
        return this.owner.runSteps.insertLineBreak(...this.anchorOf(op), op.id);
      case "insertTable":
        return this.owner.tables.insertTableBefore(
          this.removed.byId(op.before),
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
        return this.owner.strokes.insertStrokeStep(
          op.page === undefined
            ? this.removed.byId(op.paragraph)
            : this.pageById(op.page),
          op as Op & Stroke,
          op.id,
        );
      case "insertImage":
        if (op.page !== undefined) {
          return this.owner.pictures.placeImageStep(
            this.pageById(op.page),
            op as Op & Picture,
            op.id,
          );
        }
        return this.owner.pictures.insertImageStep(
          ...this.anchorOf(op),
          op as Op & Picture,
          op.id,
        );
      case "insertAnnotation":
        return this.owner.comments.insertAnnotationStep(
          ...this.anchorOf(op),
          op as Op & Note,
          op.id,
        );
      case "removeElement":
        return this.removed.removeElement(attached(this.removed.byId(op.id)));
      case "restoreElement":
        return this.owner.restore.restoreStep(op.id);
      case "insertParagraph":
        return this.owner.paragraphs.insertParagraph(
          this.removed.byId(op.after),
          op.id,
        );
      case "splitParagraph": {
        const paragraph = this.removed.byId(op.paragraph);
        const after =
          op.after === undefined ? null : this.removed.byId(op.after);
        if (after !== null && !paragraph.contains(after)) {
          throw new Error(
            `paragraph ${op.paragraph} does not hold ${op.after}`,
          );
        }
        const back = this.removed.elements.get(String(op.id));
        return back === undefined
          ? this.owner.paragraphs.splitParagraph(paragraph, after, op.id)
          : this.owner.restore.unmergeParagraph(paragraph, after, back);
      }
      case "mergeParagraph": {
        const merged = this.removed.byId(op.paragraph);
        const next = this.removed.byId(op.next);
        if (paragraphAfter(merged) !== next) {
          throw new Error(`element ${op.next} does not follow`);
        }
        return this.owner.paragraphs.mergeParagraph(merged);
      }
      case "insertSlide":
        return this.owner.slides.insertSlideStep(op.index, op.layout, op);
      case "removeSlide":
        return this.owner.slides.removeSlideStep(
          attached(this.pageById(op.page)),
        );
      case "moveSlide":
        return this.owner.slides.moveSlideStep(
          attached(this.pageById(op.page)),
          op.index,
        );
      case "insertTextBox":
        return this.owner.slides.insertTextBoxStep(
          this.pageById(op.page),
          op as Op & Box,
          op,
        );
      case "setTextStyle":
        return this.owner.styles.setRunStyle(
          this.removed.byId(op.id),
          op.style,
        );
      case "setParagraphStyle":
        return setParagraphStyle(this.removed.byId(op.id), op.style);
      case "setFrameBox":
        return this.owner.frames.setFrameBoxStep(
          this.removed.byId(op.id),
          op.box,
        );
      case "setParagraphList": {
        const listing = this.owner.listChanges.setParagraphList(
          this.removed.byId(op.id),
          op.list,
        );
        if (listing === null) {
          throw new Error(`paragraph ${op.id} cannot take that list`);
        }
        return listing;
      }
      case "setListStart": {
        const restart = this.owner.listChanges.setListStart(
          this.removed.byId(op.id),
          op.start,
        );
        if (restart === null) {
          throw new Error(`paragraph ${op.id} cannot restart`);
        }
        return restart;
      }
      case "setListLabel": {
        const relabel = this.owner.listChanges.setListLabel(
          this.removed.byId(op.id),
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

  /// The element @p op puts something at, and on which side of it.
  private anchorOf(op: Op): [HTMLElement, Where] {
    const where =
      op.parent !== undefined
        ? "parent"
        : op.after !== undefined
          ? "after"
          : "before";
    return [this.removed.byId(op[where]), where];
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
    const run = this.removed.byId(id);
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
      this.context.find<HTMLElement>(`[data-odr-page="${id}"]`) ??
      this.removed.elements.get(String(id));
    if (!page?.hasAttribute("data-odr-page")) {
      throw new Error(`no page ${id}`);
    }
    return page;
  }

  /// Runs @p move, and puts the selection back into the text it was in: a
  /// browser drops it from a node that moves.
  private keepingSelection(move: () => void) {
    const selection = this.context.selection();
    const anchor = selection?.anchorNode;
    const focus = selection?.focusNode;
    const anchorOffset = selection?.anchorOffset;
    const focusOffset = selection?.focusOffset;
    move();
    if (
      anchor?.isConnected &&
      focus?.isConnected &&
      (selection!.anchorNode !== anchor || selection!.focusNode !== focus)
    ) {
      selectUnfocused(
        boundaryIn(anchor, anchorOffset!),
        boundaryIn(focus, focusOffset!),
      );
    }
  }

  /// Runs @p change, which makes again what the page put in, and puts the
  /// selection back into it.
  remaking<T>(change: () => T) {
    const selection = this.context.selection();
    const nodes = [selection?.anchorNode, selection?.focusNode];
    const at = this.owner.presence.presence() as Partial<TextSelection> | null;
    const range = at?.ranges?.[0];
    const result = change();
    if (
      range !== undefined &&
      nodes.some((node) => node?.isConnected === false)
    ) {
      const anchor = this.owner.presence.shownPoint(range.anchor);
      const focus = this.owner.presence.shownPoint(range.focus);
      if (anchor !== null && focus !== null) {
        selectUnfocused(anchor, focus);
      }
    }
    return result;
  }

  /// A restore does not say where it puts the element, which depends on what
  /// was split, joined or put in there before.
  readonly needsOrder = (remote: Op[]) => {
    const own = this.owner.sending.sent.unanswered();
    const crosses = (ops: Op[], others: Op[]) =>
      ops.some((op) => op.op === "restoreElement") &&
      others.some((op) =>
        /^(insert(?!Text)|split|merge|remove|restore)/.test(op.op),
      );
    return crosses(remote, own) || crosses(own, remote);
  };

  /// Applies another participant's transaction to the page, whole or not at
  /// all. The page's own undo history ends there.
  readonly applyRemote = (ops: Op[]): boolean => {
    this.owner.marks.dropPending();
    // its offset may not hold any more
    this.owner.composition.composedMark = null;
    return this.owner.history.withView(() => {
      const applied: Step[] = [];
      const takeBack = () => {
        for (const step of applied.reverse()) {
          this.keepingSelection(step.revert.bind(step));
        }
      };
      try {
        for (const op of ops) {
          this.owner.sending.follow(op);
          const step = this.remoteStep(op);
          if (step !== null) {
            this.keepingSelection(step.apply.bind(step));
            applied.push(step);
          }
        }
      } catch {
        takeBack();
        return false;
      }
      this.owner.sending.sent.applied(takeBack);
      this.owner.history.done.length = 0;
      this.owner.history.undone.length = 0;
      this.owner.emptyFrames.mark();
      return true;
    });
  };
}
