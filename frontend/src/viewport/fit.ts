// The scale of the view: the one that fits it to the width, or a pinned one.

import { odr } from "../odr.ts";
import { body, paginationRoot, root } from "./dom.ts";

const framed = window.top !== window.self;

function declared(name: string): string {
  return getComputedStyle(root).getPropertyValue(name).trim();
}

// A number is the css stating the fit; `view` and `auto` ask us to measure
// it. `auto` only in a frame, where the viewport meta tag is inert.
const stated = declared("--odr-fit");
export let measures = stated === "view" || (stated === "auto" && framed);
export let fit = measures ? 1 : parseFloat(stated) || 1;
const pageFit =
  paginationRoot && paginationRoot.getAttribute("data-odr-page-fit");
let fitWidth = 0;

export function paginationFit() {
  if (!pageFit) return;
  const paged =
    paginationRoot!.classList.contains("odr-pagination-active") ||
    paginationRoot!.querySelector(".odr-pagination-original .odr-page-outer");
  fitWidth =
    paged && pageFit === "auto"
      ? Number(paginationRoot!.getAttribute("data-odr-page-fit-width")) || 0
      : 0;
  measures =
    !!paged &&
    (pageFit === "view" || (pageFit === "auto" && (framed || fitWidth > 0)));
  if (!measures) fit = 1;
}

// `null` while the view follows the fit.
export let pinned: number | null = parseFloat(declared("--odr-zoom"));

if (!isFinite(pinned)) {
  pinned = null;
}

export function applied(): number {
  return pinned !== null ? pinned : fit;
}

// Webkit divides a stated `text-size-adjust` by the css zoom, so restating
// the zoom as the percentage holds the type where its box is. Blink reads the
// same percentage as a plain multiplier, hence the probe below.
let adjustsText = false;
let adjusted = "";

function textAdjust(value: string) {
  adjusted = value;
  root.style.setProperty("-webkit-text-size-adjust", value);
  root.style.setProperty("text-size-adjust", value);
}

// A run against a stated length, so no rect convention enters. True in webkit
// and in the engines that ignore the property; false where it scales the text
// a second time.
//
// In a document of its own: a zoom on the body and an adjustment on the root
// are inherited, so in the page they would restyle and lay out all of it,
// twice.
function textAdjustHolds(): boolean {
  const frame = document.createElement("iframe");
  frame.style.cssText =
    "position:absolute;top:0;left:0;width:400px;height:0;border:0;" +
    "visibility:hidden";
  body.appendChild(frame);
  const probe = frame.contentDocument;
  if (probe === null || probe.body === null) {
    body.removeChild(frame);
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
  body.removeChild(frame);

  return unzoomed > 0 && Math.abs(zoomed - unzoomed) < unzoomed / 50;
}

export function zoomBody(zoom: number) {
  body.style.zoom = String(zoom);
  root.style.setProperty("--odr-zoom", String(zoom));
  if (adjustsText) {
    textAdjust(`${zoom * 100}%`);
  }
}

// The natural width of what the body holds, measured unscaled.
function contentWidth(): number {
  const zoom = body.style.zoom;
  const adjust = adjusted;
  // `1`, not empty: a stylesheet may carry a zoom of its own to fall back to.
  body.style.zoom = "1";
  // the percentage compensates a zoom this measurement removes
  if (adjust) {
    textAdjust("100%");
  }
  const natural = body.scrollWidth;
  body.style.zoom = zoom;
  if (adjust) {
    textAdjust(adjust);
  }
  return natural;
}

function measureFit(): number {
  const available = fitWidth || root.clientWidth;
  if (!available) {
    return fit;
  }
  const content = contentWidth();
  if (!content) {
    return fit;
  }
  // Only ever down: a page narrower than the viewport is shown at its size.
  return content > available ? available / content : 1;
}

export function refit() {
  fit = measureFit();
}

/// Holds @p zoom, or with null follows the fit.
export function pin(zoom: number | null) {
  pinned = zoom;
}

export function notify() {
  if (typeof odr.onZoomChange === "function") {
    odr.onZoomChange(applied(), pinned === null);
  }
}

export function startFit() {
  adjustsText = textAdjustHolds();
  paginationFit();
  if (measures && pinned === null) {
    refit();
  }
  // Restated inline so a css-stated zoom carries the adjustment with it.
  if (applied() !== 1) {
    zoomBody(applied());
  }
}
