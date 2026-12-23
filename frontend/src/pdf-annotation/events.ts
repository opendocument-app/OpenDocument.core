// What a host hears.

import type { AnnotationRefusedDetail } from "../../page-api";
import { odr } from "../odr.ts";
import { past, pending, undone } from "./history.ts";

/// Raised as what is pending changes, as `{count, canUndo, canRedo}`; a
/// gesture counts once it ends.
odr.onAnnotationChange = function () {};

// `{reason, page}`: `lastPage` where `removePage` would leave no page of the
// document's own, `partialDocument` where a page call would arrange a document
// of which the view shows only some pages.
odr.onAnnotationRefused = function (event) {
  console.warn(`annotation refused: ${event.reason}`);
};

/// Raised as another tool is armed, or none: `{tool}`, as `getTool` answers.
odr.onAnnotationToolChange = function () {};

let reported = pending;

export function changed() {
  if (pending === reported) {
    return;
  }
  reported = pending;
  if (typeof odr.onAnnotationChange === "function") {
    odr.onAnnotationChange({
      count: pending.length,
      canUndo: past.length > 0,
      canRedo: undone.length > 0,
    });
  }
}

export function refused(
  reason: AnnotationRefusedDetail["reason"],
  page: number,
) {
  if (typeof odr.onAnnotationRefused === "function") {
    odr.onAnnotationRefused({ reason, page });
  }
}
