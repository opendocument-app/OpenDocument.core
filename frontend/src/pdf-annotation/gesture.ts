// The gesture under way and the mark it draws.

import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

/// What a pointer does from where it goes down to where it goes up.
export interface Held {
  page: HTMLElement;
  pointer: number;
  /// What its mark is in, drawn first where no list of marks holds it yet.
  node(): SVGPathElement | null;
  move(event: PointerEvent): void;
  /// Called once it is no longer held. Not @p up where it was cancelled.
  end(up: boolean): void;
  /// Called where another follows, as its pointerup was lost.
  lost?(): void;
}

export class Gesture extends Part<Annotations> {
  held: Held | null = null;
  /// What draws the mark, and the path it gets with the next frame.
  node: SVGPathElement | null = null;
  data = "";

  private scheduled = false;

  start(held: Held) {
    this.held?.lost?.();
    this.held = held;
    this.node = held.node();
    held.page.setPointerCapture(held.pointer);
  }

  end(event: PointerEvent) {
    const held = this.held;
    if (held === null) {
      return;
    }
    const up = event.type === "pointerup";
    if (up) {
      held.move(event);
    }
    this.held = null;
    held.end(up);
    this.node = null;
  }

  /// Ends it without a result.
  cancel() {
    this.held = null;
  }

  readonly flush = () => {
    this.scheduled = false;
    this.node?.setAttribute("d", this.data);
  };

  /// One dom write per frame; a pen reports faster than the page paints.
  scheduleFlush() {
    if (!this.scheduled) {
      this.scheduled = true;
      this.context.frame(this.flush);
    }
  }
}
