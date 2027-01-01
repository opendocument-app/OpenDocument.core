// What the page took away, which a restore puts back.

import type { ElementId } from "../../page-api";
import {
  idOf,
  isLineBox,
  paragraphOf,
  putBack,
  refreshLineBox,
} from "./model.ts";
import type { Step, Undo } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

/// Where an element sat when the page took it away.
export interface RemovedFrom {
  parent: Node;
  next: (Node & { odrRemovedFrom?: RemovedFrom }) | null;
  /// See `styledLineOf`.
  styled: Element | null;
  /// Of a paragraph a merge took: what went over, the items and lists that
  /// left empty, and what takes `rejoin` back.
  moved?: Node[];
  holders?: Removable[];
  rejoined?: Undo;
}

/// An element the page may take away.
export interface Removable extends HTMLElement {
  odrRemovedFrom?: RemovedFrom;
}

/// The empty, unaddressed `x-s` the renderer writes after line break
/// @p element, or null.
export function styledLineOf(element: Element) {
  const next = element.nextSibling as Element | null;
  return element.nodeName === "BR" &&
    next?.nodeName === "X-S" &&
    !next.hasAttribute("data-odr-id") &&
    next.firstChild === null
    ? next
    : null;
}

/// Notes where @p element sits, for a restore the session sends.
export function leaving(element: Removable) {
  const styled = styledLineOf(element);
  element.odrRemovedFrom = {
    parent: element.parentNode!,
    next: pastBlanks((styled ?? element).nextSibling),
    styled,
  };
}

/// Puts @p element back where it left, as the core does: ahead of what
/// followed it, wherever that went meanwhile. Throws where that is gone.
export function putReturning(element: Removable) {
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
  const parent = next === null ? null : next.parentNode;
  putBack(parent ?? from.parent, element, next);
}

/// @p node or the first after it that is no space between elements, which
/// stays where it is as an edit moves those.
function pastBlanks(node: Node | null) {
  while (node?.nodeType === 3 && !/\S/.test((node as Text).data)) {
    node = node.nextSibling;
  }
  return node;
}

export class Removed extends Part<DocumentEditor> {
  // what the page took away, by id: a restore puts that back, not a copy
  readonly elements = new Map<string, Removable>();

  took(id: ElementId, element: Removable) {
    this.elements.set(String(id), element);
  }

  returned(id: ElementId) {
    this.elements.delete(String(id));
  }

  /// The element @p id names in the model, or in what the page took away: the
  /// session may have ordered an edit there first. Throws where there is none.
  byId(id: ElementId) {
    let found = this.owner.model.addressed(id);
    this.elements.forEach((element) => {
      // what a merge left of a paragraph holds nothing the session knows
      if (found === null && element.odrRemovedFrom!.moved === undefined) {
        found =
          element.getAttribute("data-odr-id") === String(id)
            ? element
            : element.querySelector<HTMLElement>(
                `[data-odr-id="${String(id)}"]`,
              );
      }
    });
    if (found === null) {
      throw new Error(`no element ${id}`);
    }
    return found;
  }

  removeElement(element: HTMLElement): Step {
    const parent = element.parentNode!;
    const styled = styledLineOf(element);
    const at = styled === null ? element.nextSibling : styled.nextSibling;
    const paragraph = element.nodeName === "BR" ? paragraphOf(element) : null;
    return {
      ops: [{ op: "removeElement", id: idOf(element) }],
      apply: () => {
        leaving(element);
        this.took(idOf(element), element);
        parent.removeChild(element);
        if (styled !== null) {
          parent.removeChild(styled);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
      },
      revert: () => {
        this.returned(idOf(element));
        putBack(parent, element, at);
        if (styled !== null) {
          parent.insertBefore(styled, element.nextSibling);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
      },
    };
  }

  /// Puts back what the page took away, the element @p id names or one that
  /// holds it.
  restoreStep(id: ElementId): Step {
    let key = String(id);
    let found = this.elements.get(key);
    if (found === undefined) {
      this.elements.forEach((candidate, candidateKey) => {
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
        putReturning(element);
        paragraph = element.nodeName === "X-P" ? null : paragraphOf(element);
        if (styled !== null) {
          element.parentNode!.insertBefore(styled, element.nextSibling);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
        this.elements.delete(key);
      },
      revert: () => {
        element.parentNode!.removeChild(element);
        if (styled !== null) {
          styled.parentNode!.removeChild(styled);
        }
        if (paragraph !== null) {
          refreshLineBox(paragraph);
        }
        this.elements.set(key, element);
      },
    };
  }
}
