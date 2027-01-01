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
    this.owner.addedPages.mirror();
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
    this.api.onAnnotationChange ??= () => {};
    this.api.onAnnotationRefused ??= (event) => {
      console.warn(`annotation refused: ${event.reason}`);
    };
    this.api.onAnnotationToolChange ??= () => {};
  }
}
