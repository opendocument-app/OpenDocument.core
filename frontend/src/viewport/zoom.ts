// The zoom calls of a host.

import type { PinchEvent } from "../odr.ts";
import { pointOf } from "./hold.ts";
import { Part, type Stop } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

const minZoom = 0.1;
const maxZoom = 10;

export class Zoom extends Part<Viewport> {
  private stops: Stop[] = [];
  // of the pinch under way
  private pinched = 1;

  private get fit() {
    return this.owner.fit;
  }

  private zoomBy(factor: number, event: MouseEvent) {
    // a running show fills the screen
    if (event.defaultPrevented || this.api.presentation?.state()) {
      return;
    }
    event.preventDefault();
    this.api.adjustZoom(factor, event);
  }

  // Ctrl with the wheel, which is also what a trackpad's pinch sends.
  private readonly onWheel = (event: WheelEvent) => {
    if (!event.ctrlKey) {
      return;
    }
    // a line of a wheel is about 40 pixels of a trackpad, and a notch of one
    // some 100, which is one step; a pinch sends many small deltas
    const delta =
      event.deltaMode === WheelEvent.DOM_DELTA_LINE
        ? event.deltaY * 40
        : event.deltaY;
    this.zoomBy(Math.exp(-Math.max(-60, Math.min(60, delta)) / 250), event);
  };

  // WebKit on a Mac sends its own events for the pinch.
  private readonly onPinchStart = (event: PinchEvent) => {
    event.preventDefault();
    this.pinched = 1;
  };

  private readonly onPinch = (event: PinchEvent) => {
    if (event.scale > 0) {
      this.zoomBy(event.scale / this.pinched, event);
      this.pinched = event.scale;
    }
  };

  offer() {
    this.api.setPointerZoom = (enabled) => {
      this.stops.splice(0).forEach((stop) => {
        stop();
      });
      if (!enabled) {
        return;
      }
      const target = this.context.outer;
      const active = { passive: false };
      this.stops.push(
        this.context.listen(target, "wheel", this.onWheel, active),
      );
      // fingers on a screen are the web view's
      if (navigator.maxTouchPoints === 0) {
        this.stops.push(
          this.context.listen(target, "gesturestart", this.onPinchStart),
          this.context.listen(target, "gesturechange", this.onPinch),
        );
      }
    };
    // `1` is actual size. Excludes the browser's own page and pinch zoom.
    this.api.getZoom = () => this.fit.applied();

    this.api.isZoomFitted = () => this.fit.pinned === null;

    // @p focus, a pinch's midpoint, is the point that stays put across the
    // change; the top of the viewport where none is given.
    this.api.setZoom = (value, focus) => {
      const next = Number(value);
      if (value === null || !isFinite(next)) {
        return this.fit.applied();
      }
      this.fit.pin(Math.min(maxZoom, Math.max(minZoom, next)));
      // read now, unlike a resize, which arrives relaid out
      this.owner.hold.apply(this.owner.hold.anchor(pointOf(focus)));
      return this.fit.applied();
    };

    this.api.adjustZoom = (factor, focus) =>
      this.api.setZoom(
        factor ? this.fit.applied() * Number(factor) : NaN,
        focus,
      );

    this.api.resetZoom = (focus) => {
      this.fit.pin(null);
      const target = this.owner.hold.anchor(pointOf(focus));
      if (this.fit.measures) {
        this.fit.refit();
      }
      this.owner.hold.apply(target);
      return this.fit.applied();
    };
  }
}
