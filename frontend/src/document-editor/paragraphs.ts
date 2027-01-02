// Splitting and merging paragraphs.

import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import {
  idOf,
  isLineBox,
  isListBox,
  lineBoxOf,
  MARKER,
  paragraphAfter,
  refreshLineBox,
  shellCopy,
} from "./model.ts";
import { leaving } from "./removed.ts";
import type { Removable } from "./removed.ts";
import { merges, undoAll } from "./steps.ts";
import type { ElementStep, Step, Undo } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

interface SplitStep extends Step {
  /// The paragraph the split made, null while it is not applied.
  readonly tail: HTMLElement | null;
}

/// Whether something other than the line box follows @p node.
export function followedByContent(node: Node) {
  for (let next = node.nextSibling; next !== null; next = next.nextSibling) {
    if (!isLineBox(next)) {
      return true;
    }
  }
  return false;
}

/// Splits @p element after @p stays - one of its children, or null to move
/// all of them - into a copy of itself, the one in @p copies on a redo, as
/// later steps hold it. The line box is the paragraph's own and stays out of
/// the move.
export function splitLevel(
  element: HTMLElement,
  stays: Node | null,
  id: ElementId | null,
  undoLog: Undo[],
  copies: Map<HTMLElement, HTMLElement>,
) {
  const copy = copies.get(element) ?? shellCopy(element, id);
  copies.set(element, copy);
  element.parentNode!.insertBefore(copy, element.nextSibling);
  undoLog.push(() => {
    copy.textContent = "";
    copy.parentNode!.removeChild(copy);
  });

  // What moved, in order, rather than a sibling captured per node: the one
  // after the last of them is the line box, which `refreshLineBox` replaces.
  const moved: Node[] = [];
  let node = stays === null ? element.firstChild : stays.nextSibling;
  while (node !== null) {
    const next = node.nextSibling;
    if (!isLineBox(node) && !(node as Element).matches?.(MARKER)) {
      moved.push(node);
      copy.appendChild(node);
    }
    node = next;
  }
  undoLog.push(() => {
    const box = lineBoxOf(element);
    for (const child of moved) {
      element.insertBefore(child, box);
    }
  });
  return copy;
}

/// The last element of @p paragraph an op can name, before @p end unless that
/// is null.
export function lastAddressed(paragraph: HTMLElement, end: Node | null) {
  const addressed = Array.from(
    paragraph.querySelectorAll<HTMLElement>("[data-odr-id]"),
  ).filter(
    (element) =>
      // its own, not one of a text box it holds
      element.parentElement!.closest("x-p[data-odr-id]") === paragraph &&
      (end === null ||
        (element.compareDocumentPosition(end) &
          Node.DOCUMENT_POSITION_FOLLOWING) !==
          0),
  );
  return addressed.pop() ?? null;
}

/// No `after` splits before every child, stated as an absent key.
function splitOp(paragraph: Element, after: Element | null, id: ElementId) {
  const op: Op = { op: "splitParagraph", paragraph: idOf(paragraph), id };
  if (after !== null) {
    op.after = idOf(after);
  }
  return op;
}

export class Paragraphs extends Part<DocumentEditor> {
  /// Splits @p paragraph after @p after - one of its runs, or null to move
  /// everything. Every span and link on the way up is split too.
  splitParagraph(
    paragraph: HTMLElement,
    after: HTMLElement | null,
    given?: ElementId,
  ): SplitStep {
    const id = given ?? this.owner.model.mint();
    const undoLog: Undo[] = [];
    const copies = new Map<HTMLElement, HTMLElement>();
    let tail: HTMLElement | null = null;

    return {
      get tail() {
        return tail;
      },
      ops: [splitOp(paragraph, after, id)],
      apply: () => {
        let stays: Node | null = after;
        let level =
          after === null ? paragraph : (after.parentNode as HTMLElement);
        while (level !== paragraph) {
          // as the core does: a wrapper with nothing after the cut stays whole
          if (followedByContent(stays!)) {
            splitLevel(level, stays, null, undoLog, copies);
          }
          stays = level;
          level = level.parentNode as HTMLElement;
        }
        tail = splitLevel(paragraph, stays, id, undoLog, copies);
        copies.forEach((copy, level) => {
          undoLog.push(this.owner.removed.moveEnds(level, copy));
        });
        const unsplit = this.owner.lists.splitItem(paragraph, tail);
        if (unsplit !== null) {
          undoLog.push(unsplit);
        }
        refreshLineBox(paragraph);
        refreshLineBox(tail);
      },
      revert() {
        undoAll(undoLog);
        refreshLineBox(paragraph);
        tail = null;
      },
    };
  }

  /// @p paragraph takes the children of the paragraph after it, which goes.
  mergeParagraph(paragraph: HTMLElement): Step {
    let next: Removable | null = null;
    let listed = false;
    const undoLog: Undo[] = [];
    const op = {
      op: "mergeParagraph",
      paragraph: idOf(paragraph),
      next: idOf(paragraphAfter(paragraph)),
    };
    return {
      ops: [op],
      apply: () => {
        merges.set(op, idOf(lastAddressed(paragraph, null)));
        next = paragraphAfter(paragraph)!;
        const parent = next.parentNode as Element;
        listed = isListBox(parent);
        const at = next.nextSibling;
        undoLog.push(() => {
          parent.insertBefore(next!, at);
        });
        leaving(next);
        const from = next.odrRemovedFrom!;
        from.moved = [];
        from.holders = [];

        let node = next.firstChild;
        while (node !== null) {
          const following = node.nextSibling;
          if (!isLineBox(node) && !(node as Element).matches?.(MARKER)) {
            paragraph.insertBefore(node, paragraph.lastChild);
            from.moved.push(node);
          }
          node = following;
        }
        const home = next;
        const moved = from.moved;
        undoLog.push(() => {
          // another by now, where an undone split put the texts back
          const box = lineBoxOf(home);
          for (const child of moved) {
            home.insertBefore(child, box);
          }
        });
        undoLog.push(
          this.owner.styles.takeSharedStyle(from.moved, next, paragraph),
        );
        from.rejoined = this.owner.removed.rejoin(paragraph, next, from.moved);
        undoLog.push(from.rejoined);
        parent.removeChild(next);
        this.owner.removed.took(idOf(next), next);
        // as the core does: the item and the lists that leaves empty go
        let box: Element = parent;
        while (isListBox(box) && box.firstElementChild === null) {
          const emptied = box;
          const above = box.parentNode as Element;
          const after = box.nextSibling;
          undoLog.push(() => {
            above.insertBefore(emptied, after);
          });
          leaving(box);
          from.holders.unshift(box);
          above.removeChild(box);
          box = above;
        }
        refreshLineBox(paragraph);
        if (listed) {
          this.owner.lists.renumber();
        }
      },
      revert: () => {
        this.owner.removed.returned(idOf(next!));
        undoAll(undoLog);
        refreshLineBox(paragraph);
        refreshLineBox(next!);
        if (listed) {
          this.owner.lists.renumber();
        }
      },
    };
  }

  insertParagraph(after: HTMLElement, given?: ElementId): ElementStep {
    const id = given ?? this.owner.model.mint();
    const paragraph = shellCopy(after, id);
    paragraph.appendChild(document.createElement("br"));
    return {
      element: paragraph,
      ops: [{ op: "insertParagraph", after: idOf(after), id }],
      apply() {
        after.parentNode!.insertBefore(paragraph, after.nextSibling);
      },
      revert() {
        paragraph.parentNode!.removeChild(paragraph);
      },
    };
  }
}
