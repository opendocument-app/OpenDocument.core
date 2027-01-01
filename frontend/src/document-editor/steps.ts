// The steps an edit is made of. A builder answers `{ops, apply, revert}`: what
// goes on the wire, and the two halves of doing it and taking it back.

import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import { idOf, lineBoxOf, paragraphOf, refreshLineBox } from "./model.ts";
import type { StepSelection } from "./step-selection.ts";

export interface Step {
  ops: Op[];
  apply(): void;
  revert(): void;
  /// The gesture it is part of. The log sets it.
  gesture?: number;
  selectionBefore?: StepSelection | null;
  selectionAfter?: StepSelection | null;
}

/// A step that makes an element.
export interface ElementStep extends Step {
  element: HTMLElement;
}

// the run a merge's paragraph ended with, which its inverse splits after
export const merges = new WeakMap<Op, ElementId | null>();
// `setListStart`s that make a list continue another, whose style it takes
// and which it may join; as in the core, no op takes that back
export const continuations = new WeakSet<Op>();

export type Undo = () => void;

/// Takes back what @p log notes, the last first, and empties it.
export function undoAll(log: Undo[]) {
  while (log.length > 0) {
    log.pop()!();
  }
}

/// The side of its anchor an insert goes to; `"parent"` puts it last in that.
export type Side = "before" | "after";

export type Where = Side | "parent";

/// Where a node sat.
export interface NodePlace {
  node: Node;
  parent: Node;
  next: Node | null;
}

/// The step that puts @p nodes, the element @p op names first, beside the run
/// @p anchor, or last in the paragraph @p anchor where @p where is `"parent"`.
/// @p op lacks only the place.
export function insertedBeside(
  anchor: HTMLElement,
  where: Where,
  op: Op,
  nodes: [HTMLElement, ...HTMLElement[]],
): ElementStep {
  const paragraph = where === "parent" ? anchor : paragraphOf(anchor)!;
  op[where] = idOf(anchor);
  return {
    element: nodes[0],
    ops: [op],
    apply() {
      const parent = where === "parent" ? anchor : anchor.parentNode!;
      const before =
        where === "parent"
          ? lineBoxOf(anchor)
          : where === "after"
            ? anchor.nextSibling
            : anchor;
      nodes.forEach((node) => {
        parent.insertBefore(node, before);
      });
      refreshLineBox(paragraph);
    },
    revert() {
      nodes.forEach((node) => {
        node.remove();
      });
      refreshLineBox(paragraph);
    },
  };
}
