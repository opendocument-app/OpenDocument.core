// Boxes in viewport coordinates, whatever zoom the body has.

import type { ViewportRect } from "../../page-api";
import { odr } from "../odr.ts";
import { body } from "./dom.ts";

// Whether `getBoundingClientRect` carries the zoom applied to the body;
// webkit does not. Only decidable while a zoom is applied.
let rectsZoomed: boolean | null = null;

// Rect coordinates times this are viewport coordinates.
function rectFactor(): number {
  const zoom = parseFloat(getComputedStyle(body).zoom);
  if (!isFinite(zoom) || zoom <= 0 || zoom === 1) {
    return 1;
  }
  if (rectsZoomed === null) {
    const probe = document.createElement("div");
    probe.style.cssText =
      "position:absolute;top:0;left:0;width:100px;height:100px;" +
      "box-sizing:content-box;margin:0;padding:0;border:0";
    body.appendChild(probe);
    const measured = probe.getBoundingClientRect().width;
    body.removeChild(probe);
    if (!measured) {
      return 1;
    }
    rectsZoomed = Math.abs(measured - 100 * zoom) < Math.abs(measured - 100);
  }
  return rectsZoomed ? 1 : zoom;
}

// @p element's box in viewport coordinates, shaped like a `DOMRect`.
export function boxOf(element: Element | Range): ViewportRect {
  const box = element.getBoundingClientRect();
  const factor = rectFactor();
  const left = box.left * factor;
  const top = box.top * factor;
  const width = box.width * factor;
  const height = box.height * factor;
  return {
    x: left,
    y: top,
    left,
    top,
    right: left + width,
    bottom: top + height,
    width,
    height,
  };
}

// @p element's box in the coordinates `elementFromPoint` takes, for a host
// hit-testing while a zoom is applied.
odr.getViewportRect = function (element) {
  return element && typeof element.getBoundingClientRect === "function"
    ? boxOf(element)
    : null;
};
