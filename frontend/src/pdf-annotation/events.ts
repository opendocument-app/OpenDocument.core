// What a host hears.

import type { AnnotationRefusedDetail } from "../../page-api";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

export class Events extends Part<Annotations> {
  private reported = this.owner.history.pending;

  changed() {
    if (this.owner.history.pending === this.reported) {
      return;
    }
    this.reported = this.owner.history.pending;
    this.context.emit("onAnnotationChange", {
      count: this.owner.history.pending.length,
      canUndo: this.owner.history.past.length > 0,
      canRedo: this.owner.history.undone.length > 0,
    });
  }

  refused(reason: AnnotationRefusedDetail["reason"], page: number) {
    this.context.emit("onAnnotationRefused", { reason, page });
  }

  start() {
    const api = this.api;
    /// Raised as what is pending changes, as `{count, canUndo, canRedo}`; a
    /// gesture counts once it ends.
    api.onAnnotationChange = api.onAnnotationChange || function () {};

    // `{reason, page}`: `lastPage` where `removePage` would leave no page of the
    // document's own, `partialDocument` where a page call would arrange a document
    // of which the view shows only some pages.
    api.onAnnotationRefused =
      api.onAnnotationRefused ||
      function (event) {
        console.warn(`annotation refused: ${event.reason}`);
      };

    /// Raised as another tool is armed, or none: `{tool}`, as `getTool` answers.
    api.onAnnotationToolChange = api.onAnnotationToolChange || function () {};
  }
}
