// The drawing of the marks over a page, and the marks the file has.

import { isMark } from "../history.ts";
import { frameOf, frameSize, turnBox, turnOf } from "../page-boxes.ts";
import { barPath, css, inkPath } from "./paths.ts";
import type { PendingMark, SavedInk, SavedMark } from "../types.ts";
import { Part } from "../../lifecycle.ts";
import type { Annotations } from "../annotations.ts";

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

function pathOf(annotation: PendingMark | SavedInk): SVGPathElement {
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
  return node;
}

export class Overlay extends Part<Annotations> {
  /// Draws all there is anew.
  readonly redraw = () => {
    this.owner.pageLayout.layOut();
    this.showSaved();
    this.owner.pageBoxes.pages().forEach((page) => {
      frameOf(page)
        .querySelectorAll(":scope > svg.an")
        .forEach((svg) => {
          svg.textContent = "";
        });
    });
    // finding an overlay measures its page, so once for all of its marks
    const overlays = new Map<string, SVGSVGElement | null>();
    this.owner.history.pending.filter(isMark).forEach((mark) => {
      const key = `${mark.page} ${mark.type === "highlight"}`;
      let svg = overlays.get(key);
      if (svg === undefined) {
        svg = this.overlayOf(mark);
        overlays.set(key, svg);
      }
      svg?.appendChild(pathOf(mark));
    });
    // this throws away the node a gesture draws into
    const gesture = this.owner.gesture;
    gesture.node = gesture.held?.node() ?? null;
    this.owner.addedPages.mirror();
    this.owner.handles.drawHandles();
  };

  private overlayOf(annotation: PendingMark | SavedInk): SVGSVGElement | null {
    const page = this.owner.pageBoxes.pageOf(annotation.page);
    return page && overlay(page, annotation.type === "highlight");
  }

  readonly draw = (annotation: PendingMark | SavedInk): SVGPathElement | null =>
    this.overlayOf(annotation)?.appendChild(pathOf(annotation)) ?? null;

  nodeOf(annotation: { id: number | string }): SVGPathElement | null {
    return this.context.find<SVGPathElement>(
      `[data-odr-annotation="${annotation.id}"]`,
    );
  }

  /// The marks the file has on @p page that no pending entry erases, each as a
  /// pending one with `saved`, its object.
  savedMarks(page: HTMLElement): SavedMark[] {
    const index = +page.getAttribute("data-odr-page")!;
    return Array.from(page.querySelectorAll("[data-odr-mark]"), (node) => {
      const mark: SavedMark = JSON.parse(node.getAttribute("data-odr-mark")!);
      mark.page = index;
      mark.saved = node.getAttribute("data-odr-saved")!;
      mark.id = `${index}:${mark.saved}`;
      return mark;
    }).filter((mark) => !this.owner.history.isErased(mark.page, mark.saved));
  }

  private showSaved() {
    // a page that cannot be placed on has no index
    const nodes = this.context.findAll<HTMLElement | SVGElement>(
      "[data-odr-page] [data-odr-mark]",
    );
    nodes.forEach((node) => {
      const page = node.closest("[data-odr-page]")!;
      const gone = this.owner.history.isErased(
        +page.getAttribute("data-odr-page")!,
        node.getAttribute("data-odr-saved")!,
      );
      node.style.display = gone ? "none" : "";
    });
  }

  /// Hides the file's own drawing of @p mark for one that can follow a drag.
  /// @p page may have left the document since the drag began.
  drawInPlace(page: HTMLElement, mark: SavedInk): SVGPathElement | null {
    page.querySelector<HTMLElement | SVGElement>(
      `[data-odr-saved="${mark.saved}"]`,
    )!.style.display = "none";
    return this.draw(mark);
  }
}
