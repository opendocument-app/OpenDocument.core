// Splitting and merging paragraphs.

import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import { merges } from "./inverse.ts";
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
import { leaving, putReturning } from "./removed.ts";
import type { Removable, RemovedFrom } from "./removed.ts";
import type { Step, Undo } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

interface ParagraphStep extends Step {
  paragraph: HTMLElement;
}

interface SplitStep extends Step {
  /// The paragraph the split made, null while it is not applied.
  readonly tail: HTMLElement | null;
}

/// Whether something other than the line box follows @p node.
function followedByContent(node: Node) {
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
function splitLevel(
  element: HTMLElement,
  stays: Node | null,
  id: ElementId | null,
  undoLog: Undo[],
  copies: Map<HTMLElement, HTMLElement>,
) {
  const copy = copies.get(element) || shellCopy(element, id);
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
    if (
      !isLineBox(node) &&
      !((node as Element).matches && (node as Element).matches(MARKER))
    ) {
      moved.push(node);
      copy.appendChild(node);
    }
    node = next;
  }
  undoLog.push(() => {
    const box = lineBoxOf(element);
    for (let i = 0; i < moved.length; ++i) {
      element.insertBefore(moved[i], box);
    }
  });
  return copy;
}

/// No `after` splits before every child, stated as an absent key.
function splitOp(paragraph: Element, after: Element | null, id: ElementId) {
  const op: Op = { op: "splitParagraph", paragraph: idOf(paragraph), id };
  if (after !== null) {
    op.after = idOf(after);
  }
  return op;
}

export class Paragraphs extends Part<TextEditor> {
  /// Splits @p paragraph after @p after - one of its runs, or null to move
  /// everything. Every span and link on the way up is split too.
  splitParagraph(
    paragraph: HTMLElement,
    after: HTMLElement | null,
    given?: ElementId,
  ): SplitStep {
    const id = given === undefined ? this.owner.model.mint() : given;
    let undoLog: Undo[] = [];
    const copies = new Map<HTMLElement, HTMLElement>();
    let tail: HTMLElement | null = null;

    return {
      get tail() {
        return tail;
      },
      ops: [splitOp(paragraph, after, id)],
      apply: () => {
        undoLog = [];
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
        const unsplit = this.owner.lists.splitItem(paragraph, tail);
        if (unsplit !== null) {
          undoLog.push(unsplit);
        }
        refreshLineBox(paragraph);
        refreshLineBox(tail);
      },
      revert() {
        for (let i = undoLog.length - 1; i >= 0; --i) {
          undoLog[i]();
        }
        undoLog = [];
        refreshLineBox(paragraph);
        tail = null;
      },
    };
  }

  /// Moves the places of what was taken from the end of @p paragraph and of
  /// @p next as a merge joins them, @p moved what goes over. Answers what takes
  /// that back.
  private rejoin(paragraph: Element, next: Element, moved: Node[]): Undo {
    const changes: {
      element: Removable;
      from: RemovedFrom;
      now: RemovedFrom;
    }[] = [];
    this.owner.removed.removed.forEach((element) => {
      const from = element.odrRemovedFrom!;
      const last = from.next === null || isLineBox(from.next);
      const first = from.parent === paragraph;
      if (!last || !(first ? moved.length > 0 : from.parent === next)) {
        return;
      }
      const now = Object.assign({}, from, {
        parent: paragraph,
        next: first ? moved[0] : null,
      });
      element.odrRemovedFrom = now;
      changes.push({ element, from, now });
    });
    return function () {
      changes.forEach((change) => {
        if (change.element.odrRemovedFrom === change.now) {
          change.element.odrRemovedFrom = change.from;
        }
      });
    };
  }

  /// Splits @p paragraph after @p after, or before all of it where that is
  /// null, into @p back: the paragraph a merge took returns where it was, with
  /// the lists that left empty.
  unmergeParagraph(
    paragraph: HTMLElement,
    after: HTMLElement | null,
    back: Removable,
  ): Step {
    const from = back.odrRemovedFrom!;
    let undoLog: Undo[] = [];

    /// @p stays, or the last after it that no op names and the merge did not
    /// bring: what is left of @p paragraph there.
    function pastOwn(level: Element, stays: Node | null) {
      let node = stays === null ? level.firstChild : stays.nextSibling;
      while (
        node !== null &&
        !isLineBox(node) &&
        from.moved!.indexOf(node) === -1 &&
        !(
          node.nodeType === 1 &&
          ((node as Element).hasAttribute("data-odr-id") ||
            (node as Element).querySelector("[data-odr-id]") !== null)
        )
      ) {
        stays = node;
        node = node.nextSibling;
      }
      return stays;
    }

    const revert = () => {
      for (let i = undoLog.length - 1; i >= 0; --i) {
        undoLog[i]();
      }
      undoLog = [];
      this.owner.removed.removed.set(String(idOf(back)), back);
      refreshLineBox(paragraph);
      this.owner.lists.renumber();
    };

    function putHeld(element: Removable) {
      putReturning(element);
      undoLog.push(() => {
        element.parentNode!.removeChild(element);
      });
    }

    return {
      ops: [],
      apply: () => {
        if (from.moved === undefined) {
          throw new Error("no merge took that paragraph");
        }
        let stays: Node | null = after;
        let level =
          after === null ? paragraph : (after.parentNode as HTMLElement);
        while (level !== paragraph) {
          stays = pastOwn(level, stays);
          if (followedByContent(stays!)) {
            splitLevel(level, stays, null, undoLog, new Map());
          }
          stays = level;
          level = level.parentNode as HTMLElement;
        }
        stays = pastOwn(paragraph, stays);
        try {
          from.holders!.forEach(putHeld);
          putHeld(back);
          if (paragraphAfter(paragraph) !== back) {
            throw new Error("the merged paragraph does not follow");
          }
        } catch (error) {
          revert();
          throw error;
        }
        let node = stays === null ? paragraph.firstChild : stays.nextSibling;
        const moved: Node[] = [];
        while (node !== null) {
          const next = node.nextSibling;
          if (
            !isLineBox(node) &&
            !((node as Element).matches && (node as Element).matches(MARKER))
          ) {
            moved.push(node);
            back.insertBefore(node, lineBoxOf(back));
          }
          node = next;
        }
        undoLog.push(() => {
          const box = lineBoxOf(paragraph);
          moved.forEach((each) => {
            paragraph.insertBefore(each, box);
          });
        });
        from.rejoined!();
        this.owner.removed.removed.delete(String(idOf(back)));
        // taken from the end of @p paragraph since the merge
        this.owner.removed.removed.forEach((element) => {
          const left = element.odrRemovedFrom!;
          if (left.parent === paragraph && left.next === moved[0]) {
            left.next = null;
          }
        });
        refreshLineBox(paragraph);
        refreshLineBox(back);
        this.owner.lists.renumber();
      },
      revert,
    };
  }

  /// @p paragraph takes the children of the paragraph after it, which goes.
  mergeParagraph(paragraph: HTMLElement): Step {
    let next: Removable | null = null;
    let listed = false;
    let undoLog: Undo[] = [];
    const op = {
      op: "mergeParagraph",
      paragraph: idOf(paragraph),
      next: idOf(paragraphAfter(paragraph)),
    };
    // its own, not one of a text box it holds
    const addressed = Array.from(
      paragraph.querySelectorAll("[data-odr-id]"),
    ).filter(
      (element) =>
        element.parentElement!.closest("x-p[data-odr-id]") === paragraph,
    );
    merges.set(
      op,
      addressed.length === 0 ? null : idOf(addressed[addressed.length - 1]),
    );
    return {
      ops: [op],
      apply: () => {
        undoLog = [];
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
          if (
            !isLineBox(node) &&
            !((node as Element).matches && (node as Element).matches(MARKER))
          ) {
            (function (moved: Node, from: Node, back: Node | null) {
              undoLog.push(() => {
                from.insertBefore(moved, back);
              });
            })(node, next, following);
            paragraph.insertBefore(node, paragraph.lastChild);
            from.moved.push(node);
          }
          node = following;
        }
        from.rejoined = this.rejoin(paragraph, next, from.moved);
        undoLog.push(from.rejoined);
        parent.removeChild(next);
        this.owner.removed.removed.set(String(idOf(next)), next);
        // as the core does: the item and the lists that leaves empty go
        let box: Element = parent;
        while (isListBox(box) && box.firstElementChild === null) {
          (function (emptied: Node, holder: Node, after: Node | null) {
            undoLog.push(() => {
              holder.insertBefore(emptied, after);
            });
          })(box, box.parentNode!, box.nextSibling);
          leaving(box);
          from.holders.unshift(box);
          const above = box.parentNode as Element;
          above.removeChild(box);
          box = above;
        }
        refreshLineBox(paragraph);
        if (listed) {
          this.owner.lists.renumber();
        }
      },
      revert: () => {
        this.owner.removed.removed.delete(String(idOf(next!)));
        for (let i = undoLog.length - 1; i >= 0; --i) {
          undoLog[i]();
        }
        undoLog = [];
        refreshLineBox(paragraph);
        refreshLineBox(next!);
        if (listed) {
          this.owner.lists.renumber();
        }
      },
    };
  }

  insertParagraph(after: HTMLElement, given?: ElementId): ParagraphStep {
    const id = given === undefined ? this.owner.model.mint() : given;
    const paragraph = shellCopy(after, id);
    paragraph.appendChild(document.createElement("br"));
    return {
      paragraph,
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
