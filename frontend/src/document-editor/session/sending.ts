// The page's own edits in a session: sending them, and keeping what the others
// may still name.

import type { Op, SentLog } from "../../odr.ts";
import type { ElementId } from "../../../page-api";
import { invertOp } from "./inverse.ts";
import { leaving } from "../removed.ts";
import type { Step } from "../steps.ts";
import { Part } from "../../lifecycle.ts";
import type { DocumentEditor } from "../document-editor.ts";

export class Sending extends Part<DocumentEditor> {
  readonly sent: SentLog;

  /// @p applyRemote applies ops to the page as another participant's.
  constructor(owner: DocumentEditor, applyRemote: (ops: Op[]) => boolean) {
    super(owner);
    this.sent = this.parts.editing.sentLog(invertOp, applyRemote);
  }

  /// Sends @p ops at once where the page is connected; @p takeBack runs where
  /// the session refuses them.
  send(ops: Op[], takeBack: () => void) {
    this.sent.remember(this.parts.editing.submit(ops), ops, takeBack);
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

  /// Takes @p step back, and keeps what it put in for the session to restore.
  takeBack(step: Step) {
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

  /// Applies @p step again after `takeBack`.
  applyAgain(step: Step) {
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
}
