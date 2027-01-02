// Putting back what the page took away, as the session orders it.

import type { ElementId } from "../../../page-api";
import {
  idOf,
  isLineBox,
  lineBoxOf,
  MARKER,
  paragraphAfter,
  paragraphOf,
  putBack,
  refreshLineBox,
} from "../model.ts";
import type { Model } from "../model.ts";
import { followedByContent, splitLevel } from "../paragraphs.ts";
import type { Removable } from "../removed.ts";
import { undoAll } from "../steps.ts";
import type { Step, Undo } from "../steps.ts";
import { Part } from "../../lifecycle.ts";
import type { DocumentEditor } from "../document-editor.ts";

/// @p parent, or the paragraph that has its id now: a split taken back and done
/// again makes another.
function homeOf(parent: Node, model: Model) {
  const id = parent.isConnected
    ? null
    : (parent as Element).getAttribute("data-odr-id");
  return (id === null ? null : model.addressed(id)) ?? parent;
}

/// Puts @p element back where it left, as the core does: ahead of what
/// followed it, wherever that went meanwhile. Throws where that is gone.
function putReturning(element: Removable, model: Model) {
  let from = element.odrRemovedFrom!;
  while (
    from.next?.parentNode === null &&
    from.next.odrRemovedFrom !== undefined
  ) {
    from = from.next.odrRemovedFrom;
  }
  const next = from.next;
  if (next?.parentNode === null && !isLineBox(next)) {
    throw new Error("what followed the element is gone");
  }
  putBack(next?.parentNode ?? homeOf(from.parent, model), element, next);
}

export class Restore extends Part<DocumentEditor> {
  private get removed() {
    return this.owner.removed;
  }

  /// Puts back what the page took away, the element @p id names or one that
  /// holds it.
  restoreStep(id: ElementId): Step {
    let key = String(id);
    let found = this.removed.elements.get(key);
    if (found === undefined) {
      this.removed.elements.forEach((candidate, candidateKey) => {
        if (
          found === undefined &&
          candidate.querySelector(`[data-odr-id="${key}"]`) !== null
        ) {
          found = candidate;
          key = candidateKey;
        }
      });
    }
    if (found === undefined) {
      throw new Error(`no removed element ${id}`);
    }
    const element = found;
    const styled = element.odrRemovedFrom!.styled;
    let paragraph: HTMLElement | null = null;
    return {
      ops: [],
      apply: () => {
        putReturning(element, this.owner.model);
        paragraph = element.nodeName === "X-P" ? null : paragraphOf(element);
        if (styled !== null) {
          element.parentNode!.insertBefore(styled, element.nextSibling);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
        this.removed.elements.delete(key);
      },
      revert: () => {
        element.parentNode!.removeChild(element);
        if (styled !== null) {
          styled.parentNode!.removeChild(styled);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
        this.removed.elements.set(key, element);
      },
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
    const undoLog: Undo[] = [];

    /// @p stays, or the last after it that no op names and the merge did not
    /// bring: what is left of @p paragraph there.
    function pastOwn(level: Element, stays: Node | null) {
      let node = stays === null ? level.firstChild : stays.nextSibling;
      while (
        node !== null &&
        !isLineBox(node) &&
        !from.moved!.includes(node) &&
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
      undoAll(undoLog);
      this.removed.took(idOf(back), back);
      refreshLineBox(paragraph);
      this.owner.lists.renumber();
    };

    const putHeld = (element: Removable) => {
      putReturning(element, this.owner.model);
      undoLog.push(() => {
        element.parentNode!.removeChild(element);
      });
    };

    return {
      ops: [],
      apply: () => {
        if (from.moved === undefined) {
          throw new Error("no merge took that paragraph");
        }
        undoLog.push(this.removed.keepPlaces());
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
          if (!isLineBox(node) && !(node as Element).matches?.(MARKER)) {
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
        undoLog.push(this.owner.styles.takeSharedStyle(moved, paragraph, back));
        // taken from behind what moves, so it goes along
        if (moved.length > 0) {
          this.removed.moveEnds(paragraph, back);
        }
        // taken from the end of @p paragraph since the merge
        this.removed.elements.forEach((element) => {
          const left = element.odrRemovedFrom!;
          if (left.parent === paragraph && left.next === moved[0]) {
            element.odrRemovedFrom = { ...left, next: null };
          }
        });
        from.rejoined!();
        this.removed.returned(idOf(back));
        refreshLineBox(paragraph);
        refreshLineBox(back);
        this.owner.lists.renumber();
      },
      revert,
    };
  }
}
