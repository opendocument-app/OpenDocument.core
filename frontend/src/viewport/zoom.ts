// The zoom calls of a host.

import { odr } from "../odr.ts";
import { applied, measures, pin, pinned, refit } from "./fit.ts";
import { anchor, apply, point } from "./hold.ts";

const minZoom = 0.1;
const maxZoom = 10;

// `1` is actual size. Excludes the browser's own page and pinch zoom.
odr.getZoom = function () {
  return applied();
};

odr.isZoomFitted = function () {
  return pinned === null;
};

// @p focus, a pinch's midpoint, is the point that stays put across the
// change; the top of the viewport where none is given.
odr.setZoom = function (value, focus) {
  const next = Number(value);
  if (value === null || !isFinite(next)) {
    return applied();
  }
  pin(Math.min(maxZoom, Math.max(minZoom, next)));
  // read now, unlike a resize, which arrives relaid out
  apply(anchor(point(focus)));
  return applied();
};

odr.adjustZoom = function (factor, focus) {
  return odr.setZoom(factor ? applied() * Number(factor) : NaN, focus);
};

odr.resetZoom = function (focus) {
  pin(null);
  const target = anchor(point(focus));
  if (measures) {
    refit();
  }
  apply(target);
  return applied();
};
