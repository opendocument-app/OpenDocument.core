// The pointer gestures and the selection, handed to the armed tool.

import { toBox } from "./page-boxes.ts";
import { takesPointer } from "./tools.ts";
import { Part } from "../lifecycle.ts";
import type { Stop } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

export class Pointer extends Part<Annotations> {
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
      !this.owner.tools.options.markOnSelection ||
      !this.owner.tools.tool ||
      takesPointer(this.owner.tools.tool) ||
      this.pointerDown
    ) {
      return;
    }
    this.settle?.();
    this.settle = this.context.timeout(() => {
      this.owner.selection.markSelection(
        this.owner.tools.tool,
        this.owner.tools.color,
        false,
      );
    }, 50);
  }

  private updateSelecting() {
    const selection = this.context.selection();
    this.context.outer.classList.toggle(
      "odr-selecting",
      this.dragging ||
        (this.handles && selection !== null && !selection.isCollapsed),
    );
  }

  readonly onPointerDown = (event: PointerEvent) => {
    if (!this.context.reaches(event.target)) {
      return;
    }
    // another pointer cannot take over a stroke; the same one going down again
    // lost its pointerup and starts afresh
    if (
      this.owner.live.livePointer() !== null &&
      event.pointerId !== this.owner.live.livePointer()
    ) {
      return;
    }
    if (event.button === 0 && this.owner.stamps.startAdjusting(event)) {
      return;
    }
    this.tap =
      this.owner.tools.tool === null && event.button === 0
        ? { pointer: event.pointerId, x: event.clientX, y: event.clientY }
        : null;
    this.pointerDown = true;
    // a new gesture supersedes a mark the previous one had queued
    this.settle?.();
    const target = event.target as Element;
    this.dragging = !(target.closest && target.closest(".lk"));
    // handles move without pointer events
    this.handles = event.pointerType !== "mouse";
    this.updateSelecting();
    if (this.owner.tools.tool === "stamp" && event.button === 0) {
      this.owner.stamps.startStamp(event);
      return;
    }
    if (
      (this.owner.tools.tool !== "ink" && this.owner.tools.tool !== "eraser") ||
      event.button !== 0 ||
      !this.owner.drawing.inkTakes(event)
    ) {
      return;
    }
    const scale = this.owner.pageBoxes.layoutScale(
      this.owner.pageBoxes.shownPage(),
    );
    const x = event.clientX * scale;
    const y = event.clientY * scale;
    const page = this.owner.pageBoxes.pageAt(x, y);
    if (!page) {
      return;
    }
    event.preventDefault();
    const p = toBox(page, x, y);
    if (this.owner.tools.tool === "eraser") {
      this.owner.drawing.startErasing(page, p, event.pointerId);
      return;
    }
    this.owner.drawing.startStroke(page, p, event.pointerId);
  };

  readonly onPointerMove = (event: PointerEvent) => {
    if (
      this.owner.live.placing &&
      event.pointerId === this.owner.live.placing.pointer
    ) {
      this.owner.stamps.moveStamp(event);
      return;
    }
    if (
      this.owner.live.adjusting &&
      event.pointerId === this.owner.live.adjusting.pointer
    ) {
      this.owner.stamps.adjust(event);
      return;
    }
    if (
      this.owner.live.erasing &&
      event.pointerId === this.owner.live.erasing.pointer
    ) {
      this.owner.drawing.moveEraser(event);
      return;
    }
    this.owner.drawing.moveStroke(event);
  };

  readonly onPointerUp = (event: PointerEvent) => {
    if (
      this.owner.live.livePointer() !== null &&
      event.pointerId !== this.owner.live.livePointer()
    ) {
      return;
    }
    if (this.owner.live.adjusting) {
      this.owner.stamps.endAdjusting(event);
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
    if (this.owner.live.placing) {
      this.owner.stamps.endStamp(event);
      return;
    }
    if (this.owner.live.erasing) {
      this.owner.drawing.endErasing(event);
      return;
    }
    this.owner.drawing.endStroke(event);
  };

  readonly onSelectionChange = () => {
    this.updateSelecting();
    this.scheduleMark();
  };
}
