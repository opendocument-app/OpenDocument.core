// Boxes in viewport coordinates, whatever zoom the body has.

import type { ViewportRect } from "../../page-api";
import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

export class Boxes extends Part<Viewport> {
  // Whether `getBoundingClientRect` carries the zoom applied to the body. WebKit
  // before 27 takes it out, and the scroll position off only then. Only
  // decidable while a zoom is applied.
  private rectsZoomed: boolean | null = null;

  // The zoom that rects leave out.
  private rectFactor(): number {
    const zoom = parseFloat(getComputedStyle(this.owner.body).zoom);
    if (!isFinite(zoom) || zoom <= 0 || zoom === 1) {
      return 1;
    }
    if (this.rectsZoomed === null) {
      const probe = document.createElement("div");
      probe.style.cssText =
        "position:absolute;top:0;left:0;width:100px;height:100px;" +
        "box-sizing:content-box;margin:0;padding:0;border:0";
      this.owner.body.appendChild(probe);
      const measured = probe.getBoundingClientRect().width;
      this.owner.body.removeChild(probe);
      if (!measured) {
        return 1;
      }
      this.rectsZoomed =
        Math.abs(measured - 100 * zoom) < Math.abs(measured - 100);
    }
    return this.rectsZoomed ? 1 : zoom;
  }

  // @p element's box in viewport coordinates, shaped like a `DOMRect`.
  boxOf(element: Element | Range): ViewportRect {
    const box = element.getBoundingClientRect();
    const factor = this.rectFactor();
    const left = box.left * factor + window.scrollX * (factor - 1);
    const top = box.top * factor + window.scrollY * (factor - 1);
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

  offer() {
    // @p element's box in the coordinates `elementFromPoint` takes, for a host
    // hit-testing while a zoom is applied.
    this.api.getViewportRect = (element) =>
      element && typeof element.getBoundingClientRect === "function"
        ? this.boxOf(element)
        : null;

    this.api.getPageRect = (index) => {
      const page =
        typeof index === "number" ? this.owner.pageList[index] : undefined;
      return page && page.getClientRects().length > 0 ? this.boxOf(page) : null;
    };
  }
}
