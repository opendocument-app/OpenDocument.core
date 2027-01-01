// The page's own edits in a session: sending them, and keeping what the others
// may still name.

import type { Op, SentLog } from "../../odr.ts";
import type { ElementId } from "../../../page-api";
import { invertOp } from "./inverse.ts";
import { idOf } from "../model.ts";
import { lastAddressed } from "../paragraphs.ts";
import { leaving } from "../removed.ts";
import { merges } from "../steps.ts";
import type { Step } from "../steps.ts";
import { Part } from "../../lifecycle.ts";
import type { DocumentEditor } from "../document-editor.ts";

export class Sending extends Part<DocumentEditor> {
  readonly sent: SentLog;

  // what `merges` holds of the merges sent, by the paragraph each took: an op
  // rewritten past another's edit is a new object
  private readonly seams = new Map<ElementId, ElementId | null>();

  /// @p applyRemote applies ops to the page as another participant's.
  constructor(owner: DocumentEditor, applyRemote: (ops: Op[]) => boolean) {
    super(owner);
    this.sent = this.parts.editing.sentLog(this.invertShown, applyRemote);
  }

  /// The op that takes @p op back from the page as it is now: others may have
  /// put something at the end of a paragraph that took the next.
  private readonly invertShown = (op: Op) => {
    const moved =
      op.op === "mergeParagraph"
        ? this.owner.removed.elements.get(String(op.next))?.odrRemovedFrom
            ?.moved
        : undefined;
    if (moved !== undefined) {
      const end = moved.find((node) => node.isConnected) ?? null;
      const paragraph = this.owner.removed.byId(op.paragraph);
      merges.set(op, idOf(lastAddressed(paragraph, end)));
    } else if (op.op === "mergeParagraph" && !merges.has(op)) {
      merges.set(op, this.seams.get(op.next) ?? null);
    }
    return invertOp(op);
  };

  /// Sends @p ops at once where the page is connected; @p takeBack runs where
  /// the session refuses them.
  send(ops: Op[], takeBack: () => void) {
    ops.forEach((op) => {
      const seam = merges.get(op);
      if (seam !== undefined) {
        this.seams.set(op.next, seam);
      }
    });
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
