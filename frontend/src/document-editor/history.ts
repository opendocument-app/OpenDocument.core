// The log a save reads and undo takes back.

import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import { coalesce } from "./coalesce.ts";
import { inverseOf, invertOp, redoOf } from "./inverse.ts";
import { leaving } from "./removed.ts";
import type { Step } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

/// The steps of the gesture @p log ends with, in the order they are in.
function lastGesture(log: Step[]) {
  const gesture = log[log.length - 1]?.gesture;
  let first = log.length;
  while (first > 0 && log[first - 1].gesture === gesture) {
    --first;
  }
  return log.slice(first);
}

export class History extends Part<DocumentEditor> {
  // a step holds the operations it puts on the wire and the two halves of
  // taking it back; `done` is what a save reads, `undone` what redo replays
  readonly done: Step[] = [];
  readonly undone: Step[] = [];
  readonly sent = this.parts.editing.sentLog(invertOp, (ops) =>
    this.owner.remote.applyRemote(ops),
  );

  /// The gesture under way: undo and redo take all steps of one together.
  gesture = 0;

  // calls of `withView` under way, and whether one changed the log: a host
  // hears of a gesture once, as reading the log takes in all of it
  private held = 0;
  private unheard = false;

  beginGesture() {
    return ++this.gesture;
  }

  /// Runs @p action as one change of the page: the view follows at its end, and
  /// the steps it logs get the selection before and after it.
  withView<T>(action: () => T): T {
    const view = this.owner.stepSelections.view();
    const before = view.capture();
    const first = this.done.length;
    if (this.held === 0) {
      this.owner.lists.hold();
    }
    ++this.held;
    view.begin();
    try {
      return action();
    } finally {
      if (this.held === 1) {
        this.owner.lists.settle();
      }
      const after = view.capture();
      for (let i = first; i < this.done.length; ++i) {
        if (!this.done[i].selectionBefore) {
          this.done[i].selectionBefore = before;
          this.done[i].selectionAfter = after;
        }
      }
      view.end();
      --this.held;
      if (this.held === 0 && this.unheard) {
        this.logChanged();
      }
    }
  }

  private logChanged() {
    this.unheard = this.held > 0;
    if (!this.unheard) {
      this.parts.editing.changed();
      this.owner.emptyFrames.mark(this.owner.model.selectedPage());
    }
  }

  perform<T extends Step | null>(step: T): T {
    if (step === null) {
      return step;
    }
    step.apply();
    return this.record(step);
  }

  /// Puts @p step on the log without applying it: the page shows it already.
  /// A connected page sends its ops at once.
  record<T extends Step>(step: T): T {
    step.gesture = this.gesture;
    this.done.push(step);
    this.undone.length = 0;
    this.sent.remember(this.parts.editing.submit(step.ops), step.ops, () => {
      step.revert();
      this.done.splice(this.done.lastIndexOf(step), 1);
    });
    this.logChanged();
    return step;
  }

  /// The ids of what @p step put in, as the session may restore those; none
  /// without a session.
  private madeBy(step: Step): ElementId[] {
    return !this.api.editing.isConnected()
      ? []
      : step.ops
          .map(invertOp)
          .filter(
            (op): op is Op =>
              op !== null && /^remove(Element|Slide)$/.test(op.op),
          )
          .map((op) => (op.op === "removeSlide" ? op.page : op.id));
  }

  private takeBack(step: Step) {
    const made = this.madeBy(step).map((id) => {
      const element =
        this.owner.model.addressed(id) ??
        this.context.find<HTMLElement>(`[data-odr-page="${id}"]`);
      if (element !== null) {
        leaving(element);
      }
      return { id, element };
    });
    step.revert();
    made.forEach((each) => {
      if (each.element?.parentNode === null) {
        this.owner.removed.took(each.id, each.element);
      }
    });
  }

  private applyAgain(step: Step) {
    step.apply();
    this.madeBy(step).forEach((id) => {
      this.owner.removed.returned(id);
    });
  }

  /// The first child of @p layer that waits for the session's answer: what
  /// another participant put there lies under it. Null for none.
  unordered(layer: Element) {
    return (
      Array.from(layer.children).find((child) =>
        this.sent.inserted(child.getAttribute("data-odr-id")),
      ) ?? null
    );
  }

  /// Takes back the last gesture; false where there is none.
  undo() {
    const steps = lastGesture(this.done);
    if (steps.length === 0) {
      return false;
    }
    const inverse = this.api.editing.isConnected() ? inverseOf(steps) : [];
    if (inverse === null) {
      this.parts.editing.refuse("unsupportedEdit", null);
      return false;
    }
    for (const step of steps.slice().reverse()) {
      this.done.pop();
      this.takeBack(step);
      this.undone.push(step);
    }
    this.sent.remember(this.parts.editing.submit(inverse), inverse, () => {
      for (const step of steps) {
        this.applyAgain(step);
        this.undone.splice(this.undone.lastIndexOf(step), 1);
        this.done.push(step);
      }
    });
    this.owner.stepSelections.restore(steps[0].selectionBefore);
    this.parts.editing.changed();
    this.owner.emptyFrames.mark();
    return true;
  }

  /// Does the gesture last taken back again; false where there is none.
  redo() {
    // the step taken back last is the one to do first
    const steps = lastGesture(this.undone).reverse();
    if (steps.length === 0) {
      return false;
    }
    const again = this.api.editing.isConnected() ? redoOf(steps) : [];
    if (again === null) {
      this.parts.editing.refuse("unsupportedEdit", null);
      return false;
    }
    for (const step of steps) {
      this.undone.pop();
      this.applyAgain(step);
      this.done.push(step);
    }
    this.sent.remember(this.parts.editing.submit(again), again, () => {
      for (const step of steps.slice().reverse()) {
        this.takeBack(step);
        this.done.splice(this.done.lastIndexOf(step), 1);
        this.undone.push(step);
      }
    });
    this.owner.stepSelections.restore(steps[steps.length - 1].selectionAfter);
    this.parts.editing.changed();
    this.owner.emptyFrames.mark();
    return true;
  }

  readonly operations = () => {
    const ops: Op[] = [];
    for (const step of this.done) {
      for (const op of step.ops) {
        ops.push(op);
      }
    }
    return coalesce(ops);
  };
}
