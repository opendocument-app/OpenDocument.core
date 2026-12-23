// The drawing of the marks over a page, and the marks the file has.

import { turnTransform } from "./geometry.ts";
import { isErased } from "./history.ts";
import { live } from "./live.ts";
import { frameOf, frameSize, pageOf, turnOf } from "./page-boxes.ts";
import { barPath, css, inkPath } from "./paths.ts";
import type { PendingMark, SavedInk, SavedMark } from "./types.ts";

const SVG = "http://www.w3.org/2000/svg";

/// Two overlays per page: `multiply` for the washes that have to let the
/// text through, and a normal one for the marks drawn on top of it.
function overlay(page: HTMLElement, multiply: boolean): SVGSVGElement {
  const name = multiply ? "an an-m" : "an";
  const frame = frameOf(page);
  let svg = frame.querySelector<SVGSVGElement>(`:scope > svg[class="${name}"]`);
  if (!svg) {
    svg = document.createElementNS(SVG, "svg");
    svg.setAttribute("class", name);
    svg.setAttribute("preserveAspectRatio", "none");
    frame.appendChild(svg);
  }
  const size = frameSize(page);
  svg.setAttribute("viewBox", `0 0 ${size[0] * 0.75} ${size[1] * 0.75}`);
  // no content turns it before the page has loaded
  if (frame === page) {
    turnBox(svg, turnOf(page), `${size[0]}px`, `${size[1]}px`);
  }
  return svg;
}

/// Turns @p element, @p width by @p height, about the corner of its page.
export function turnBox(
  element: HTMLElement | SVGElement,
  q: number,
  width: string,
  height: string,
) {
  const style = element.style;
  style.width = q === 0 ? "" : width;
  style.height = q === 0 ? "" : height;
  style.transformOrigin = q === 0 ? "" : "0 0";
  style.transform = turnTransform(q, width, height);
}

export function draw(
  annotation: PendingMark | SavedInk,
): SVGPathElement | null {
  const page = pageOf(annotation.page);
  if (!page) {
    return null;
  }
  const svg = overlay(page, annotation.type === "highlight");
  const node = document.createElementNS(SVG, "path");
  if (annotation.type === "ink") {
    node.setAttribute("d", inkPath(annotation.strokes));
    node.setAttribute("fill", "none");
    node.setAttribute("stroke", css(annotation.color));
    node.setAttribute("stroke-width", String(annotation.width));
    node.setAttribute("stroke-linecap", "round");
    node.setAttribute("stroke-linejoin", "round");
  } else {
    node.setAttribute(
      "d",
      annotation.boxes.map(barPath(annotation.type)).join(" "),
    );
    if (annotation.type === "squiggly") {
      node.setAttribute("fill", "none");
      node.setAttribute("stroke", css(annotation.color));
      node.setAttribute("stroke-width", "1");
    } else {
      node.setAttribute("fill", css(annotation.color));
    }
  }
  node.setAttribute("data-odr-annotation", String(annotation.id));
  svg.appendChild(node);
  return node;
}

export function nodeOf(annotation: {
  id: number | string;
}): SVGPathElement | null {
  return document.querySelector<SVGPathElement>(
    `[data-odr-annotation="${annotation.id}"]`,
  );
}

/// The marks the file has on @p page that no pending entry erases, each as a
/// pending one with `saved`, its object.
export function savedMarks(page: HTMLElement): SavedMark[] {
  const index = +page.getAttribute("data-odr-page")!;
  return Array.from(page.querySelectorAll("[data-odr-mark]"), (node) => {
    const mark: SavedMark = JSON.parse(node.getAttribute("data-odr-mark")!);
    mark.page = index;
    mark.saved = node.getAttribute("data-odr-saved")!;
    mark.id = `${index}:${mark.saved}`;
    return mark;
  }).filter((mark) => !isErased(mark.page, mark.saved));
}

export function showSaved() {
  // a page that cannot be placed on has no index
  const nodes = document.querySelectorAll<HTMLElement | SVGElement>(
    "[data-odr-page] [data-odr-mark]",
  );
  nodes.forEach((node) => {
    const page = node.closest("[data-odr-page]")!;
    const gone = isErased(
      +page.getAttribute("data-odr-page")!,
      node.getAttribute("data-odr-saved")!,
    );
    node.style.display = gone ? "none" : "";
  });
}

/// Hides the file's own drawing of @p mark for one that can follow a drag.
export function drawInPlace(mark: SavedInk): SVGPathElement | null {
  live.adjusting!.page.querySelector<HTMLElement | SVGElement>(
    `[data-odr-saved="${mark.saved}"]`,
  )!.style.display = "none";
  return draw(mark);
}
