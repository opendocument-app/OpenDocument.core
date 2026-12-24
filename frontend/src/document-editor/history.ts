// The log a save reads and undo takes back.

import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import { coalesce } from "./coalesce.ts";
import { inverseOf, invertOp, redoOf } from "./inverse.ts";
import { leaving } from "./removed.ts";
import type { Step } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

export class History extends Part<TextEditor> {
  // a step holds the operations it puts on the wire and the two halves of
  // taking it back; `done` is what a save reads, `undone` what redo replays
  readonly done: Step[] = [];
  readonly undone: Step[] = [];
  readonly sent = this.parts.editing.sentLog(invertOp, (ops) =>
    this.owner.remote.applyRemote(ops),
  );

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
    step.gesture = this.owner.state.gesture;
    this.done.push(step);
    this.undone.length = 0;
    this.sent.remember(this.parts.editing.submit(step.ops), step.ops, () => {
      step.revert();
      this.done.splice(this.done.lastIndexOf(step), 1);
    });
    this.owner.model.logChanged();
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
        this.owner.model.addressed(id) ||
        this.context.find<HTMLElement>(`[data-odr-page="${id}"]`);
      if (element !== null) {
        leaving(element);
      }
      return { id, element };
    });
    step.revert();
    made.forEach((each) => {
      if (each.element !== null && each.element.parentNode === null) {
        this.owner.removed.removed.set(String(each.id), each.element);
      }
    });
  }

  private applyAgain(step: Step) {
    step.apply();
    this.madeBy(step).forEach((id) => {
      this.owner.removed.removed.delete(String(id));
    });
  }

  /// The first child of @p layer that waits for the session's answer: what
  /// another participant put there lies under it. Null for none.
  unordered(layer: Element) {
    return (
      Array.from(layer.children).find((child) =>
        this.sent.inserted(child.getAttribute("data-odr-id")),
      ) || null
    );
  }

  /// Takes back the last gesture; false where there is none.
  readonly undo = () => {
    this.owner.composition.finishComposition();
    return this.owner.model.withView(() => {
      this.owner.composition.recordWritten();
      if (this.done.length === 0) {
        return false;
      }
      const taken = this.done[this.done.length - 1].gesture;
      const steps: Step[] = [];
      for (
        let at = this.done.length - 1;
        at >= 0 && this.done[at].gesture === taken;
        --at
      ) {
        steps.unshift(this.done[at]);
      }
      const inverse = this.api.editing.isConnected() ? inverseOf(steps) : [];
      if (inverse === null) {
        this.parts.editing.refuse("unsupportedEdit", null);
        return false;
      }
      let step!: Step;
      while (
        this.done.length > 0 &&
        this.done[this.done.length - 1].gesture === taken
      ) {
        step = this.done.pop()!;
        this.takeBack(step);
        this.undone.push(step);
      }
      this.sent.remember(this.parts.editing.submit(inverse), inverse, () => {
        for (let i = 0; i < steps.length; ++i) {
          this.applyAgain(steps[i]);
          this.undone.splice(this.undone.lastIndexOf(steps[i]), 1);
          this.done.push(steps[i]);
        }
      });
      if (step.caretBefore !== undefined) {
        this.owner.edits.restore(step.caretBefore);
      } else {
        this.owner.model.restoreSelection(step.selectionBefore);
      }
      this.parts.editing.changed();
      this.owner.frames.markFrames();
      return true;
    });
  };

  /// Does the gesture last taken back again; false where there is none.
  readonly redo = () => {
    this.owner.composition.finishComposition();
    return this.owner.model.withView(() => {
      this.owner.composition.recordWritten();
      if (this.undone.length === 0) {
        return false;
      }
      const given = this.undone[this.undone.length - 1].gesture;
      const steps: Step[] = [];
      let at = this.undone.length - 1;
      for (; at >= 0 && this.undone[at].gesture === given; --at) {
        steps.push(this.undone[at]);
      }
      const again = this.api.editing.isConnected() ? redoOf(steps) : [];
      if (again === null) {
        this.parts.editing.refuse("unsupportedEdit", null);
        return false;
      }
      let step!: Step;
      while (
        this.undone.length > 0 &&
        this.undone[this.undone.length - 1].gesture === given
      ) {
        step = this.undone.pop()!;
        this.applyAgain(step);
        this.done.push(step);
      }
      this.sent.remember(this.parts.editing.submit(again), again, () => {
        for (let i = steps.length - 1; i >= 0; --i) {
          this.takeBack(steps[i]);
          this.done.splice(this.done.lastIndexOf(steps[i]), 1);
          this.undone.push(steps[i]);
        }
      });
      this.owner.model.restoreSelection(step.selectionAfter);
      this.parts.editing.changed();
      this.owner.frames.markFrames();
      return true;
    });
  };

  readonly operations = () => {
    const ops: Op[] = [];
    for (let i = 0; i < this.done.length; ++i) {
      for (let j = 0; j < this.done[i].ops.length; ++j) {
        ops.push(this.done[i].ops[j]);
      }
    }
    return coalesce(ops);
  };
}
