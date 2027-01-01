// The pointer gestures and the selection, handed to the armed tool.

import { takesPointer } from "./tools.ts";
import { Part } from "../lifecycle.ts";
import type { Stop } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

export class Pointer extends Part<Annotations> {
  private get gesture() {
    return this.owner.gesture;
  }

  private get tools() {
    return this.owner.tools;
  }

  private pointerDown = false;
  private settle: Stop | null = null;

  // where a pointer went down with no tool armed: `{pointer, x, y}`
  private tap: { pointer: number; x: number; y: number } | null = null;

  /// A link would take a dragged selection's end to the page's end.
  private dragging = false;
  private handles = false;

  /// A drag fires `selectionchange` on every character it covers, so the mark
  /// waits for the gesture that makes it to end rather than taking the first
  /// character and tearing the selection out from under the pointer.
  private scheduleMark() {
    if (
      !this.tools.options.markOnSelection ||
      !this.tools.tool ||
      takesPointer(this.tools.tool) ||
      this.pointerDown
    ) {
      return;
    }
    this.settle?.();
    this.settle = this.context.timeout(() => {
      this.owner.textMarks.markSelection(
        this.tools.tool,
        this.tools.color,
        false,
      );
    }, 50);
  }

  private updateSelecting() {
    const selection = this.context.selection();
    this.context.root.classList.toggle(
      "odr-selecting",
      this.dragging ||
        (this.handles && selection !== null && !selection.isCollapsed),
    );
  }

  readonly onPointerDown = (event: PointerEvent) => {
    if (!this.context.reaches(event.target)) {
      return;
    }
    // another pointer cannot take over a gesture; the same one going down again
    // lost its pointerup and starts afresh
    const held = this.gesture.held;
    if (held !== null && event.pointerId !== held.pointer) {
      return;
    }
    this.tap = null;
    if (event.button === 0 && this.owner.stamps.startAdjusting(event)) {
      return;
    }
    const tool = this.tools.tool;
    if (tool === null && event.button === 0) {
      this.tap = {
        pointer: event.pointerId,
        x: event.clientX,
        y: event.clientY,
      };
    }
    this.pointerDown = true;
    // a new gesture supersedes a mark the previous one had queued
    this.settle?.();
    const target = event.target as Element;
    this.dragging = !target.closest?.(".lk");
    // handles move without pointer events
    this.handles = event.pointerType !== "mouse";
    this.updateSelecting();
    if (
      event.button !== 0 ||
      !takesPointer(tool) ||
      (tool !== "stamp" && !this.owner.drawing.inkTakes(event))
    ) {
      return;
    }
    const page = this.owner.pageBoxes.pageUnder(event);
    if (!page) {
      return;
    }
    event.preventDefault();
    if (tool === "stamp") {
      this.owner.stamps.startStamp(page, event);
    } else if (tool === "eraser") {
      this.owner.drawing.startErasing(page, event);
    } else {
      this.owner.drawing.startStroke(page, event);
    }
  };

  readonly onPointerMove = (event: PointerEvent) => {
    const held = this.gesture.held;
    if (event.pointerId === held?.pointer) {
      held.move(event);
    }
  };

  readonly onPointerUp = (event: PointerEvent) => {
    const held = this.gesture.held;
    if (held !== null && event.pointerId !== held.pointer) {
      return;
    }
    if (
      this.tap &&
      event.type === "pointerup" &&
      event.pointerId === this.tap.pointer &&
      Math.hypot(event.clientX - this.tap.x, event.clientY - this.tap.y) <= 5
    ) {
      this.owner.stamps.selectAt(event);
    }
    this.pointerDown = false;
    this.dragging = false;
    this.updateSelecting();
    this.scheduleMark();
    this.gesture.end(event);
  };

  readonly onSelectionChange = () => {
    this.updateSelecting();
    this.scheduleMark();
  };
}
