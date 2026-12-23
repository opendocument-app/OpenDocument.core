// The log a save reads and undo takes back.

import { odr } from "../odr.ts";
import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import { coalesce } from "./coalesce.ts";
import { finishComposition, recordWritten } from "./composition.ts";
import { restore } from "./edits.ts";
import { markFrames } from "./frames.ts";
import { inverseOf, invertOp, redoOf } from "./inverse.ts";
import {
  addressed,
  logChanged,
  plainView,
  viewAdapter,
  withView,
} from "./model.ts";
import type { SelectionView } from "./model.ts";
import { applyRemote } from "./remote.ts";
import { leaving, removed } from "./removed.ts";
import { state } from "./state.ts";
import type { Step } from "./steps.ts";

// a step holds the operations it puts on the wire and the two halves of
// taking it back; `done` is what a save reads, `undone` what redo replays
export const done: Step[] = [];
export const undone: Step[] = [];

export function perform<T extends Step | null>(step: T): T {
  if (step === null) {
    return step;
  }
  step.apply();
  return record(step);
}

/// Puts @p step on the log without applying it: the page shows it already.
/// A connected page sends its ops at once.
export function record<T extends Step>(step: T): T {
  step.gesture = state.gesture;
  done.push(step);
  undone.length = 0;
  sent.remember(odr.editing.submit(step.ops), step.ops, () => {
    step.revert();
    done.splice(done.lastIndexOf(step), 1);
  });
  logChanged();
  return step;
}

/// The ids of what @p step put in, as the session may restore those; none
/// without a session.
function madeBy(step: Step): ElementId[] {
  return !odr.editing.isConnected()
    ? []
    : step.ops
        .map(invertOp)
        .filter(
          (op): op is Op =>
            op !== null && /^remove(Element|Slide)$/.test(op.op),
        )
        .map((op) => (op.op === "removeSlide" ? op.page : op.id));
}

function takeBack(step: Step) {
  const made = madeBy(step).map((id) => {
    const element =
      addressed(id) ||
      document.querySelector<HTMLElement>(`[data-odr-page="${id}"]`);
    if (element !== null) {
      leaving(element);
    }
    return { id, element };
  });
  step.revert();
  made.forEach((each) => {
    if (each.element !== null && each.element.parentNode === null) {
      removed.set(String(each.id), each.element);
    }
  });
}

function applyAgain(step: Step) {
  step.apply();
  madeBy(step).forEach((id) => {
    removed.delete(String(id));
  });
}

export const sent = odr.editing.sentLog(invertOp, applyRemote);

/// The first child of @p layer that waits for the session's answer: what
/// another participant put there lies under it. Null for none.
export function unordered(layer: Element) {
  return (
    Array.from(layer.children).find((child) =>
      sent.inserted(child.getAttribute("data-odr-id")),
    ) || null
  );
}

/// Takes back the last gesture; false where there is none.
export function undo() {
  finishComposition();
  return withView(() => {
    recordWritten();
    if (done.length === 0) {
      return false;
    }
    const taken = done[done.length - 1].gesture;
    const steps: Step[] = [];
    for (
      let at = done.length - 1;
      at >= 0 && done[at].gesture === taken;
      --at
    ) {
      steps.unshift(done[at]);
    }
    const inverse = odr.editing.isConnected() ? inverseOf(steps) : [];
    if (inverse === null) {
      odr.editing.refuse("unsupportedEdit", null);
      return false;
    }
    let step!: Step;
    while (done.length > 0 && done[done.length - 1].gesture === taken) {
      step = done.pop()!;
      takeBack(step);
      undone.push(step);
    }
    sent.remember(odr.editing.submit(inverse), inverse, () => {
      for (let i = 0; i < steps.length; ++i) {
        applyAgain(steps[i]);
        undone.splice(undone.lastIndexOf(steps[i]), 1);
        done.push(steps[i]);
      }
    });
    const view: SelectionView = viewAdapter() || plainView;
    if (step.caretBefore !== undefined) {
      restore(step.caretBefore);
    } else {
      view.restore(step.selectionBefore);
    }
    odr.editing.changed();
    markFrames();
    return true;
  });
}

/// Does the gesture last taken back again; false where there is none.
export function redo() {
  finishComposition();
  return withView(() => {
    recordWritten();
    if (undone.length === 0) {
      return false;
    }
    const given = undone[undone.length - 1].gesture;
    const steps: Step[] = [];
    let at = undone.length - 1;
    for (; at >= 0 && undone[at].gesture === given; --at) {
      steps.push(undone[at]);
    }
    const again = odr.editing.isConnected() ? redoOf(steps) : [];
    if (again === null) {
      odr.editing.refuse("unsupportedEdit", null);
      return false;
    }
    let step!: Step;
    while (undone.length > 0 && undone[undone.length - 1].gesture === given) {
      step = undone.pop()!;
      applyAgain(step);
      done.push(step);
    }
    sent.remember(odr.editing.submit(again), again, () => {
      for (let i = steps.length - 1; i >= 0; --i) {
        takeBack(steps[i]);
        done.splice(done.lastIndexOf(steps[i]), 1);
        undone.push(steps[i]);
      }
    });
    ((viewAdapter() || plainView) as SelectionView).restore(
      step.selectionAfter,
    );
    odr.editing.changed();
    markFrames();
    return true;
  });
}

export function operations() {
  const ops: Op[] = [];
  for (let i = 0; i < done.length; ++i) {
    for (let j = 0; j < done[i].ops.length; ++j) {
      ops.push(done[i].ops[j]);
    }
  }
  return coalesce(ops);
}
