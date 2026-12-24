// The scale of the view: the one that fits it to the width, or a pinned one.

import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

const inFrame = window.top !== window.self;

function finite(value: string): number | null {
  const number = parseFloat(value);
  return isFinite(number) ? number : null;
}

export class Fit extends Part<Viewport> {
  // A number is the css stating the fit; `view` and `auto` ask us to measure
  // it. `auto` only in a frame or a part of a page, where the viewport meta tag
  // is inert.
  private readonly framed = inFrame || !this.context.whole;
  private readonly stated = this.declared("--odr-fit");
  measures = this.stated === "view" || (this.stated === "auto" && this.framed);
  fit = this.measures ? 1 : parseFloat(this.stated) || 1;

  private readonly pageFit =
    this.owner.paginationRoot &&
    this.owner.paginationRoot.getAttribute("data-odr-page-fit");

  private fitWidth = 0;

  // `null` while the view follows the fit.
  pinned: number | null = finite(this.declared("--odr-zoom"));

  // Webkit divides a stated `text-size-adjust` by the css zoom, so restating
  // the zoom as the percentage holds the type where its box is. Blink reads the
  // same percentage as a plain multiplier, hence the probe below.
  private adjustsText = false;
  private adjusted = "";

  private declared(name: string): string {
    return getComputedStyle(this.context.outer).getPropertyValue(name).trim();
  }

  paginationFit() {
    if (!this.pageFit) return;
    const paged =
      this.owner.paginationRoot!.classList.contains("odr-pagination-active") ||
      this.owner.paginationRoot!.querySelector(
        ".odr-pagination-original .odr-page-outer",
      );
    this.fitWidth =
      paged && this.pageFit === "auto"
        ? Number(
            this.owner.paginationRoot!.getAttribute("data-odr-page-fit-width"),
          ) || 0
        : 0;
    this.measures =
      !!paged &&
      (this.pageFit === "view" ||
        (this.pageFit === "auto" && (this.framed || this.fitWidth > 0)));
    if (!this.measures) this.fit = 1;
  }

  applied(): number {
    return this.pinned !== null ? this.pinned : this.fit;
  }

  private textAdjust(value: string) {
    this.adjusted = value;
    const outer = this.context.outer;
    this.context.setStyle(outer, "-webkit-text-size-adjust", value);
    this.context.setStyle(outer, "text-size-adjust", value);
  }

  // A run against a stated length, so no rect convention enters. True in webkit
  // and in the engines that ignore the property; false where it scales the text
  // a second time.
  //
  // In a document of its own: a zoom on the body and an adjustment on the root
  // are inherited, so in the page they would restyle and lay out all of it,
  // twice.
  private textAdjustHolds(): boolean {
    const frame = document.createElement("iframe");
    frame.style.cssText =
      "position:absolute;top:0;left:0;width:400px;height:0;border:0;" +
      "visibility:hidden";
    this.owner.body.appendChild(frame);
    const probe = frame.contentDocument;
    if (probe === null || probe.body === null) {
      this.owner.body.removeChild(frame);
      return false;
    }
    probe.body.style.margin = "0";
    const ruler = probe.createElement("div");
    ruler.style.cssText =
      "position:absolute;top:0;left:0;width:400px;height:0;overflow:hidden";
    const run = probe.createElement("span");
    run.style.cssText = "font:100px/1 monospace;white-space:pre";
    run.textContent = "MMMMMMMMMM";
    ruler.appendChild(run);
    probe.body.appendChild(ruler);

    function ratio() {
      const length = ruler.getBoundingClientRect().width;
      return length ? run.getBoundingClientRect().width / length : 0;
    }

    const unzoomed = ratio();
    probe.body.style.zoom = "0.5";
    probe.documentElement.style.setProperty("-webkit-text-size-adjust", "50%");
    probe.documentElement.style.setProperty("text-size-adjust", "50%");
    const zoomed = ratio();
    this.owner.body.removeChild(frame);

    return unzoomed > 0 && Math.abs(zoomed - unzoomed) < unzoomed / 50;
  }

  zoomBody(zoom: number) {
    this.context.setStyle(this.owner.body, "zoom", String(zoom));
    this.context.setStyle(this.context.outer, "--odr-zoom", String(zoom));
    if (this.adjustsText) {
      this.textAdjust(`${zoom * 100}%`);
    }
  }

  // The natural width of what the body holds, measured unscaled.
  private contentWidth(): number {
    const zoom = this.owner.body.style.zoom;
    const adjust = this.adjusted;
    // `1`, not empty: a stylesheet may carry a zoom of its own to fall back to.
    this.context.setStyle(this.owner.body, "zoom", "1");
    // the percentage compensates a zoom this measurement removes
    if (adjust) {
      this.textAdjust("100%");
    }
    const natural = this.owner.body.scrollWidth;
    this.context.setStyle(this.owner.body, "zoom", zoom);
    if (adjust) {
      this.textAdjust(adjust);
    }
    return natural;
  }

  private measureFit(): number {
    const available = this.fitWidth || this.context.port.room;
    if (!available) {
      return this.fit;
    }
    const content = this.contentWidth();
    if (!content) {
      return this.fit;
    }
    // Only ever down: a page narrower than the viewport is shown at its size.
    return content > available ? available / content : 1;
  }

  refit() {
    this.fit = this.measureFit();
  }

  /// Holds @p zoom, or with null follows the fit.
  pin(zoom: number | null) {
    this.pinned = zoom;
  }

  notify() {
    this.context.emit("onZoomChange", this.applied(), this.pinned === null);
  }

  startFit() {
    this.adjustsText = this.textAdjustHolds();
    this.paginationFit();
    if (this.measures && this.pinned === null) {
      this.refit();
    }
    // Restated inline so a css-stated zoom carries the adjustment with it.
    if (this.applied() !== 1) {
      this.zoomBody(this.applied());
    }
  }
}
