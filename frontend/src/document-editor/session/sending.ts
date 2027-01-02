// The page's own edits in a session: sending them, and keeping what the others
// may still name.

import type { Op, SentLog } from "../../odr.ts";
import type { ElementId } from "../../../page-api";
import { invertOp } from "./inverse.ts";
import { idOf, paragraphOf } from "../model.ts";
import { lastAddressed } from "../paragraphs.ts";
import { leaving } from "../removed.ts";
import { merges } from "../steps.ts";
import type { Step } from "../steps.ts";
import { Part } from "../../lifecycle.ts";
import type { DocumentEditor } from "../document-editor.ts";

/// Gives the merges of @p now, which are those of @p before rewritten, what
/// `merges` holds: a rewrite drops and reorders none.
function carryMerges(before: Op[], now: Op[]) {
  const held = before.filter((op) => op.op === "mergeParagraph");
  now
    .filter((op) => op.op === "mergeParagraph")
    .forEach((op, i) => {
      merges.set(op, merges.get(held[i]) ?? null);
    });
}

export class Sending extends Part<DocumentEditor> {
  readonly sent: SentLog;

  /// @p applyRemote applies ops to the page as another participant's.
  constructor(owner: DocumentEditor, applyRemote: (ops: Op[]) => boolean) {
    super(owner);
    this.sent = this.parts.editing.sentLog(invertOp, applyRemote, carryMerges);
  }

  /// Keeps what `merges` holds of the unanswered merges past @p op, which
  /// another participant made and the page is about to show. What goes in after
  /// the end of the first paragraph is that one's, and before the start of the
  /// second its.
  follow(op: Op) {
    this.sent.unanswered().forEach((sent) => {
      const end = merges.get(sent) ?? null;
      if (end === null) {
        return;
      }
      if (op.op === "removeElement" && String(op.id) === String(end)) {
        const element = this.owner.removed.byId(end);
        const paragraph = paragraphOf(element);
        if (paragraph !== null) {
          merges.set(sent, idOf(lastAddressed(paragraph, element)));
        }
      } else if (
        op.op !== "splitParagraph" &&
        op.after !== undefined &&
        String(op.after) === String(end)
      ) {
        merges.set(sent, op.id);
      }
    });
  }

  /// A restore does not say where it puts the element, which depends on what
  /// was split, joined, moved or put in there before.
  readonly needsOrder = (remote: Op[]) => {
    const own = this.sent.unanswered();
    const crosses = (ops: Op[], others: Op[]) =>
      ops.some((op) => op.op === "restoreElement") &&
      others.some((op) =>
        /^(insert(?!Text)|split|merge|move|remove|restore)/.test(op.op),
      );
    return crosses(remote, own) || crosses(own, remote);
  };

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
