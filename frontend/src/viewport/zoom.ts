// The zoom calls of a host.

import { point } from "./hold.ts";
import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

const minZoom = 0.1;
const maxZoom = 10;

export class Zoom extends Part<Viewport> {
  start() {
    // `1` is actual size. Excludes the browser's own page and pinch zoom.
    this.api.getZoom = () => {
      return this.owner.fit.applied();
    };

    this.api.isZoomFitted = () => {
      return this.owner.fit.pinned === null;
    };

    // @p focus, a pinch's midpoint, is the point that stays put across the
    // change; the top of the viewport where none is given.
    this.api.setZoom = (value, focus) => {
      const next = Number(value);
      if (value === null || !isFinite(next)) {
        return this.owner.fit.applied();
      }
      this.owner.fit.pin(Math.min(maxZoom, Math.max(minZoom, next)));
      // read now, unlike a resize, which arrives relaid out
      this.owner.hold.apply(this.owner.hold.anchor(point(focus)));
      return this.owner.fit.applied();
    };

    this.api.adjustZoom = (factor, focus) => {
      return this.api.setZoom(
        factor ? this.owner.fit.applied() * Number(factor) : NaN,
        focus,
      );
    };

    this.api.resetZoom = (focus) => {
      this.owner.fit.pin(null);
      const target = this.owner.hold.anchor(point(focus));
      if (this.owner.fit.measures) {
        this.owner.fit.refit();
      }
      this.owner.hold.apply(target);
      return this.owner.fit.applied();
    };
  }
}
