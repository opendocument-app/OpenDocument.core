// The edits of the other participants.

import type { Op, Stroke } from "../odr.ts";
import type { ElementId } from "../../page-api";
import { insertAnnotation } from "./comments.ts";
import type { Note } from "./comments.ts";
import { markFrames, setFrameBox } from "./frames.ts";
import type { Box } from "./frames.ts";
import { done, undone } from "./history.ts";
import {
  setListLabel,
  setListStart,
  setParagraphList,
} from "./list-changes.ts";
import { dropPending } from "./marks.ts";
import { paragraphAfter, withView } from "./model.ts";
import {
  insertParagraph,
  mergeParagraph,
  splitParagraph,
  unmergeParagraph,
} from "./paragraphs.ts";
import { insertImage, placeImage } from "./pictures.ts";
import type { Picture } from "./pictures.ts";
import { byId, removed, removeElement, restoreStep } from "./removed.ts";
import {
  slideInsertion,
  slideMove,
  slideRemoval,
  textBoxInsertion,
} from "./slides.ts";
import { state } from "./state.ts";
import { appendRun, insertLineBreak, insertRun, setRunText } from "./steps.ts";
import type { Step } from "./steps.ts";
import { insertStroke } from "./strokes.ts";
import { setParagraphStyle, setRunStyle } from "./styles.ts";
import { insertTableBefore, remoteTableStep } from "./tables.ts";

/// The step that applies another participant's @p op to this page. Throws
/// if the page lacks an element the op names.
function remoteStep(op: Op): Step | null {
  switch (op.op) {
    case "setText":
      return setRunText(checkedRun(op.id, 0, op.from, op.from), op.text);
    case "insertText":
    case "deleteText": {
      const at = op.offset;
      const run = checkedRun(
        op.id,
        at,
        op.op === "deleteText" ? op.text : "",
        null,
      );
      const text = run.textContent;
      return setRunText(
        run,
        op.op === "insertText"
          ? text.slice(0, at) + op.text + text.slice(at)
          : text.slice(0, at) + text.slice(at + op.text.length),
      );
    }
    case "insertRun":
      if (op.parent !== undefined) {
        return appendRun(byId(op.parent), op.text, op.id);
      }
      return op.after !== undefined
        ? insertRun(byId(op.after), "after", op.text, op.id)
        : insertRun(byId(op.before), "before", op.text, op.id);
    case "insertLineBreak":
      if (op.parent !== undefined) {
        return insertLineBreak(byId(op.parent), "parent", op.id);
      }
      return op.after !== undefined
        ? insertLineBreak(byId(op.after), "after", op.id)
        : insertLineBreak(byId(op.before), "before", op.id);
    case "insertTable":
      return insertTableBefore(
        byId(op.before),
        op.rows,
        op.columns,
        op.id,
        op.paragraphs,
      );
    case "insertRows":
    case "insertColumns":
    case "deleteRows":
    case "deleteColumns":
      return remoteTableStep(op);
    case "insertStroke":
      return insertStroke(
        op.page === undefined ? byId(op.paragraph) : pageById(op.page),
        op as Op & Stroke,
        op.id,
      );
    case "insertImage":
      if (op.page !== undefined) {
        return placeImage(pageById(op.page), op as Op & Picture, op.id);
      }
      if (op.parent !== undefined) {
        return insertImage(
          byId(op.parent),
          "parent",
          op as Op & Picture,
          op.id,
        );
      }
      return op.after !== undefined
        ? insertImage(byId(op.after), "after", op as Op & Picture, op.id)
        : insertImage(byId(op.before), "before", op as Op & Picture, op.id);
    case "insertAnnotation":
      if (op.parent !== undefined) {
        return insertAnnotation(
          byId(op.parent),
          "parent",
          op as Op & Note,
          op.id,
        );
      }
      return op.after !== undefined
        ? insertAnnotation(byId(op.after), "after", op as Op & Note, op.id)
        : insertAnnotation(byId(op.before), "before", op as Op & Note, op.id);
    case "removeElement":
      return removeElement(attached(byId(op.id)));
    case "restoreElement":
      return restoreStep(op.id);
    case "insertParagraph":
      return insertParagraph(byId(op.after), op.id);
    case "splitParagraph": {
      const paragraph = byId(op.paragraph);
      const after = op.after === undefined ? null : byId(op.after);
      const back = removed.get(String(op.id));
      return back === undefined
        ? splitParagraph(paragraph, after, op.id)
        : unmergeParagraph(paragraph, after, back);
    }
    case "mergeParagraph": {
      const merged = byId(op.paragraph);
      const next = byId(op.next);
      if (paragraphAfter(merged) !== next) {
        throw new Error(`element ${op.next} does not follow`);
      }
      return mergeParagraph(merged);
    }
    case "insertSlide":
      return slideInsertion(op.index, op.layout, op);
    case "removeSlide":
      return slideRemoval(attached(pageById(op.page)));
    case "moveSlide":
      return slideMove(attached(pageById(op.page)), op.index);
    case "insertTextBox":
      return textBoxInsertion(pageById(op.page), op as Op & Box, op);
    case "setTextStyle":
      return setRunStyle(byId(op.id), op.style);
    case "setParagraphStyle":
      return setParagraphStyle(byId(op.id), op.style);
    case "setFrameBox":
      return setFrameBox(byId(op.id), op.box);
    case "setParagraphList": {
      const listing = setParagraphList(byId(op.id), op.list);
      if (listing === null) {
        throw new Error(`paragraph ${op.id} cannot take that list`);
      }
      return listing;
    }
    case "setListStart": {
      const restart = setListStart(byId(op.id), op.start);
      if (restart === null) {
        throw new Error(`paragraph ${op.id} cannot restart`);
      }
      return restart;
    }
    case "setListLabel": {
      const relabel = setListLabel(byId(op.id), op.label);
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
function checkedRun(
  id: ElementId,
  offset: number,
  expected: string,
  whole: string | null,
) {
  const run = byId(id);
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
function pageById(id: ElementId) {
  const page =
    document.querySelector<HTMLElement>(`[data-odr-page="${id}"]`) ||
    removed.get(String(id));
  if (page === undefined || !page.hasAttribute("data-odr-page")) {
    throw new Error(`no page ${id}`);
  }
  return page;
}

function attached(element: HTMLElement) {
  if (element.parentNode === null) {
    throw new Error("the page took that element away already");
  }
  return element;
}

/// Applies another participant's transaction to the page, whole or not at
/// all. The page's own undo history ends there.
export function applyRemote(ops: Op[]): boolean {
  dropPending();
  // its offset may not hold any more
  state.composedMark = null;
  return withView(() => {
    const applied: Step[] = [];
    try {
      for (let i = 0; i < ops.length; ++i) {
        const step = remoteStep(ops[i]);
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
    done.length = 0;
    undone.length = 0;
    markFrames();
    return true;
  });
}
