// The steps an edit is made of. A builder answers `{ops, apply, revert}`: what
// goes on the wire, and the two halves of doing it and taking it back.

import type { Op } from "../odr.ts";
import type { Place } from "./caret.ts";
import type { StepSelection } from "./model.ts";

export interface Step {
  ops: Op[];
  apply(): void;
  revert(): void;
  /// The gesture it is part of. The log sets it.
  gesture?: number;
  selectionBefore?: StepSelection | null;
  selectionAfter?: StepSelection | null;
  /// Where undo puts the caret instead of `selectionBefore`.
  caretBefore?: Place;
}

export interface RunStep extends Step {
  run: HTMLElement;
}

export interface ElementStep extends Step {
  element: HTMLElement;
}

export type Undo = () => void;

/// The side of its anchor an insert goes to; `"parent"` puts it last in that.
export type Side = "before" | "after";

export type Where = Side | "parent";

/// Where a node sat.
export interface NodePlace {
  node: Node;
  parent: Node;
  next: Node | null;
}
