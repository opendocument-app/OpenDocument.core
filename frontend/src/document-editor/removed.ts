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

/// @p node or the first after it that is no space between elements, which
/// stays where it is as an edit moves those.
function pastBlanks(node: Node | null) {
  while (node?.nodeType === 3 && !/\S/.test((node as Text).data)) {
    node = node.nextSibling;
  }
  return node;
}

/// Whether @p next, what followed a place, was the end of its paragraph.
function isEnd(next: Node | null) {
  return next === null || isLineBox(next);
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

  /// Answers what puts the places of all that is taken away now back.
  keepPlaces(): Undo {
    const places = Array.from(this.elements.values(), (element) => ({
      element,
      from: element.odrRemovedFrom!,
    }));
    return () => {
      places.forEach((place) => {
        place.element.odrRemovedFrom = place.from;
      });
    };
  }

  /// Moves the places of what was taken from the end of @p paragraph and of
  /// @p next as a merge joins them, @p moved what goes over. Answers what takes
  /// that back.
  rejoin(paragraph: Element, next: Element, moved: Node[]): Undo {
    const changes: {
      element: Removable;
      from: RemovedFrom;
      now: RemovedFrom;
    }[] = [];
    this.elements.forEach((element) => {
      const from = element.odrRemovedFrom!;
      const last = isEnd(from.next);
      const first = from.parent === paragraph;
      if (!last || !(first ? moved.length > 0 : from.parent === next)) {
        return;
      }
      const now = { ...from, parent: paragraph, next: first ? moved[0] : null };
      element.odrRemovedFrom = now;
      changes.push({ element, from, now });
    });
    return () => {
      changes.forEach((change) => {
        // a split and a merge since leave another object for the same place
        const from = change.element.odrRemovedFrom!;
        if (
          from.parent === change.now.parent &&
          (from.next === change.now.next ||
            (isEnd(from.next) && isEnd(change.now.next)))
        ) {
          change.element.odrRemovedFrom = change.from;
        }
      });
    };
  }

  /// Moves the places at the end of @p element to @p tail, which a split made:
  /// past the cut, as the core has it. Answers what takes that back.
  moveEnds(element: Element, tail: Element): Undo {
    const moved: { element: Removable; from: RemovedFrom }[] = [];
    this.elements.forEach((each) => {
      const from = each.odrRemovedFrom!;
      if (from.parent === element && isEnd(from.next)) {
        moved.push({ element: each, from });
        each.odrRemovedFrom = { ...from, parent: tail, next: null };
      }
    });
    return () => {
      moved.forEach((each) => {
        each.element.odrRemovedFrom = each.from;
      });
    };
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
    // noted as it goes: a redo of a list change before makes other boxes
    let parent: Node;
    let at: Node | null;
    const styled = styledLineOf(element);
    const paragraph = element.nodeName === "BR" ? paragraphOf(element) : null;
    return {
      ops: [{ op: "removeElement", id: idOf(element) }],
      apply: () => {
        parent = element.parentNode!;
        at = (styled ?? element).nextSibling;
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
}
