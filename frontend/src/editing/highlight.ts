// Marks drawn over the page that the editor never sees, a tint of ranges and a
// caret with a label. See
// `docs/design/collaborative-editing.md`, presence item 5.

import { define } from "../odr.ts";
import type { Edge, OutlineBox, ScreenRect, ShownSelection } from "../odr.ts";
import { Installed, type Stop } from "../lifecycle.ts";
import type { Port } from "../port.ts";

interface ScreenPoint {
  left: number;
  top: number;
}

interface CaretBox extends ScreenPoint {
  height: number;
}

interface ScreenEdges extends ScreenPoint {
  right: number;
  bottom: number;
}

interface Away {
  edge: Edge;
  rect: ScreenEdges | null;
}

/// A mark with what draws it.
interface DrawnMark {
  element: HTMLElement;
  label: HTMLElement;
  marker: HTMLElement;
  reveal: (() => void) | null;
  color: string | null;
  where: string | null | undefined;
  resolve: (() => ShownSelection | null) | null;
  boxes: HTMLElement[];
  at: ScreenPoint | null;
  fade: Stop | null;
}

const GLIDE = "transform 80ms linear";
const LABEL_SHOWN = 3000;
const tints = typeof CSS !== "undefined" && CSS.highlights !== undefined;

/// Important, as `document-dark.css` clears the background of every `div`.
function paint(element: HTMLElement, background: string) {
  element.style.setProperty("background", background, "important");
}

function reducedMotion() {
  return (
    typeof window.matchMedia === "function" &&
    window.matchMedia("(prefers-reduced-motion: reduce)").matches
  );
}

/// The line box @p caret, a collapsed range, sits on; null where it shows
/// nothing, as in an element without text.
function rectOf(caret: Range): DOMRect | null {
  const rects = caret.getClientRects();
  if (rects.length > 0) {
    return rects[rects.length - 1];
  }
  const node = caret.startContainer;
  const element = node.nodeType === 1 ? (node as Element) : node.parentElement;
  if (element === null || !element.isConnected) {
    return null;
  }
  const box = element.getBoundingClientRect();
  return box.height === 0 ? null : box;
}

function tint(name: string, ranges: Range[]) {
  if (!tints) {
    return;
  }
  const highlight = new Highlight();
  ranges.forEach((range) => {
    highlight.add(range);
  });
  CSS.highlights.set(name, highlight);
}

const ARROWS: Record<Edge, string> = {
  top: "\u2191",
  bottom: "\u2193",
  left: "\u2190",
  right: "\u2192",
};

const MARGIN = 6;

/// Which edge of the view @p rect lies past, null for none: it shows.
function edgePast(rect: ScreenEdges, port: Port): Edge | null {
  if (rect.bottom < port.top) {
    return "top";
  }
  if (rect.top > port.bottom) {
    return "bottom";
  }
  if (rect.right < port.left) {
    return "left";
  }
  if (rect.left > port.right) {
    return "right";
  }
  return null;
}

/// The edge of the view @p rect lies past with that rect, null where it
/// shows.
function awayFrom(rect: ScreenEdges, port: Port): Away | null {
  const edge = edgePast(rect, port);
  return edge === null ? null : { edge, rect };
}

/// Pins @p mark's marker to the edge of the view @p away names, across
/// from where it is along that edge.
function placeMarker(mark: DrawnMark, away: Away | null, port: Port) {
  const marker = mark.marker;
  if (away === null) {
    marker.style.display = "none";
    return;
  }
  marker.textContent =
    ARROWS[away.edge] +
    (mark.label.textContent ? ` ${mark.label.textContent}` : "");
  paint(marker, mark.color!);
  marker.style.display = "";
  const width = marker.offsetWidth;
  const height = marker.offsetHeight;
  const clamp = function (value: number, from: number, to: number) {
    return Math.max(from + MARGIN, Math.min(value, to - MARGIN));
  };
  const rect = away.rect;
  const left =
    away.edge === "left"
      ? port.left + MARGIN
      : away.edge === "right"
        ? port.right - width - MARGIN
        : clamp(
            rect === null ? port.left + (port.width - width) / 2 : rect.left,
            port.left,
            port.right - width,
          );
  const top =
    away.edge === "top"
      ? port.top + MARGIN
      : away.edge === "bottom"
        ? port.bottom - height - MARGIN
        : clamp(
            rect === null ? port.top + (port.height - height) / 2 : rect.top,
            port.top,
            port.bottom - height,
          );
  marker.style.transform = `translate(${left}px,${top}px)`;
}

class Highlights extends Installed {
  // past `<body>`, which is the editable root, and fixed, so a scroll in any
  // container only moves what it places
  private layer: HTMLElement | null = null;
  private rules: HTMLStyleElement | null = null;
  private readonly marks = new Map<string, DrawnMark>();
  private frame = false;

  /// The page's highlights are of all its documents.
  private nameOf(key: string) {
    return this.context.whole ? `odr-${key}` : `odr-${this.context.id}-${key}`;
  }

  private ensureLayer() {
    if (this.layer !== null) {
      return;
    }
    this.layer = document.createElement("div");
    this.layer.className = "odr-highlight-layer";
    this.layer.setAttribute("aria-hidden", "true");
    this.layer.style.cssText =
      "position:fixed;inset:0;pointer-events:none;overflow:hidden;z-index:2147483646";
    document.documentElement.appendChild(this.layer);
    this.rules = document.createElement("style");
    document.head.appendChild(this.rules);
  }

  private tintRules() {
    let text = "";
    this.marks.forEach((mark, key) => {
      text += `::highlight(${this.nameOf(key)}){background-color:color-mix(in srgb,${
        mark.color
      } 28%,transparent)}`;
    });
    this.rules!.textContent = text;
  }

  /// Outlines @p boxes in @p mark's color, each an element or `{rect, fill,
  /// dashed}` with `rect` a function answering where it is on screen, null
  /// for nowhere; `fill` tints it. Answers the first that shows, or null.
  private outline(
    mark: DrawnMark,
    boxes: (Element | OutlineBox)[],
  ): ScreenRect | null {
    let first: ScreenRect | null = null;
    let used = 0;
    boxes.forEach((given) => {
      const element = given.nodeType === 1;
      const rect = element
        ? given.getBoundingClientRect()
        : (given as OutlineBox).rect();
      if (rect === null || (rect.width === 0 && rect.height === 0)) {
        return;
      }
      first = first || rect;
      let box = mark.boxes[used];
      if (box === undefined) {
        box = document.createElement("div");
        box.className = "odr-highlight-box";
        box.style.cssText =
          "position:absolute;left:0;top:0;box-sizing:border-box";
        this.layer!.appendChild(box);
        mark.boxes.push(box);
      }
      box.style.border =
        !element && (given as OutlineBox).fill
          ? "none"
          : `2px ${(given as OutlineBox).dashed ? "dashed " : "solid "}${mark.color}`;
      paint(
        box,
        !element && (given as OutlineBox).fill
          ? `color-mix(in srgb,${mark.color} 18%,transparent)`
          : "none",
      );
      box.style.width = `${rect.width}px`;
      box.style.height = `${rect.height}px`;
      box.style.transform = `translate(${rect.left}px,${rect.top}px)`;
      box.style.display = "";
      ++used;
    });
    for (let i = used; i < mark.boxes.length; ++i) {
      mark.boxes[i].style.display = "none";
    }
    return first;
  }

  /// Where a mark lies that nothing of shows: @p target's box, or where its
  /// page is beside the one shown, which a single-page layout hides. Null
  /// where it shows or there is nothing to tell.
  private awayOf(
    target: Element | null | undefined,
    away: Edge | null | undefined,
  ): Away | null {
    if (away) {
      return { edge: away, rect: null };
    }
    if (!target || !target.isConnected) {
      return null;
    }
    const rect = target.getBoundingClientRect();
    if (rect.width > 0 || rect.height > 0) {
      return awayFrom(rect, this.context.port);
    }
    const page = target.closest(".odr-page");
    const shown = this.context.find(".odr-page-current");
    if (page === null || shown === null || page === shown) {
      return null;
    }
    const before =
      page.compareDocumentPosition(shown) & Node.DOCUMENT_POSITION_FOLLOWING;
    return { edge: before ? "top" : "bottom", rect: null };
  }

  /// Draws @p mark as its `resolve` finds it now: the page may have laid
  /// its text out anew since. Where none of it is in view, a marker on the
  /// edge of the view says which way it is.
  private readonly place = (mark: DrawnMark, key: string) => {
    const found: ShownSelection = mark.resolve!() || {};
    tint(this.nameOf(key), found.ranges || []);
    const framed = this.outline(mark, found.boxes || []);
    const caret = found.caret || null;
    let rect: CaretBox | null = caret === null ? null : rectOf(caret);
    // a frame's label sits on its top edge, where a caret of no height goes
    if (rect === null && framed !== null) {
      rect = { left: framed.left + 1, top: framed.top, height: 0 };
    }
    placeMarker(
      mark,
      rect === null
        ? this.awayOf(found.target, found.away)
        : awayFrom(
            {
              left: rect.left,
              right: rect.left + 2,
              top: rect.top,
              bottom: rect.top + Math.max(rect.height, 1),
            },
            this.context.port,
          ),
      this.context.port,
    );
    if (rect === null) {
      mark.element.style.display = "none";
      return;
    }
    const element = mark.element;
    const last = mark.at;
    // along a line it glides, anywhere else it jumps
    const glides =
      last !== null &&
      element.style.display !== "none" &&
      Math.abs(last.top - rect.top) < 1 &&
      Math.abs(last.left - rect.left) < 4 * rect.height &&
      !reducedMotion();
    element.style.transition = glides ? GLIDE : "none";
    element.style.display = "";
    element.style.height = `${rect.height}px`;
    element.style.transform = `translate(${rect.left}px,${rect.top}px)`;
    // under the caret where the view leaves no room above it
    const below = rect.top - this.context.port.top < mark.label.offsetHeight;
    mark.label.style.bottom = below ? "auto" : "100%";
    mark.label.style.top = below ? "100%" : "auto";
    mark.at = { left: rect.left, top: rect.top };
  };

  private readonly draw = () => {
    this.frame = false;
    if (this.layer !== null) {
      this.context.port.clip(this.layer);
    }
    this.marks.forEach(this.place);
  };

  private readonly schedule = () => {
    if (!this.frame && this.marks.size > 0) {
      this.frame = true;
      this.context.frame(this.draw);
    }
  };

  private showLabel(mark: DrawnMark) {
    mark.label.style.opacity = "1";
    if (mark.fade !== null) {
      mark.fade();
    }
    mark.fade = this.context.timeout(() => {
      mark.label.style.opacity = "0";
    }, LABEL_SHOWN);
  }

  private create(key: string): DrawnMark {
    this.ensureLayer();
    const element = document.createElement("div");
    element.className = "odr-highlight-caret";
    element.setAttribute("data-odr-highlight", key);
    element.style.cssText =
      "position:absolute;left:0;top:0;width:2px;margin-left:-1px;display:none";
    const label = document.createElement("div");
    label.className = "odr-highlight-label";
    label.style.cssText =
      "position:absolute;left:0;white-space:nowrap;font:12px/1.4 sans-serif;" +
      "color:#fff;padding:0 4px;border-radius:3px 3px 3px 0;transition:opacity 300ms";
    element.appendChild(label);
    this.layer!.appendChild(element);
    const marker = document.createElement("div");
    marker.className = "odr-highlight-marker";
    marker.setAttribute("data-odr-highlight-marker", key);
    marker.style.cssText =
      "position:absolute;left:0;top:0;display:none;white-space:nowrap;font:12px/1.6 sans-serif;" +
      "color:#fff;padding:0 6px;border-radius:9px;cursor:pointer;pointer-events:auto;" +
      "box-shadow:0 1px 3px rgba(0,0,0,.3)";
    this.layer!.appendChild(marker);
    const created: DrawnMark = {
      element,
      label,
      marker,
      reveal: null,
      color: null,
      where: null,
      resolve: null,
      boxes: [],
      at: null,
      fade: null,
    };
    marker.addEventListener("click", () => {
      if (typeof created.reveal === "function") {
        created.reveal();
      }
    });
    return created;
  }

  start() {
    this.context.own(() => {
      this.parts.highlight!.keys().forEach(this.parts.highlight!.remove);
      if (this.layer !== null) {
        this.layer.remove();
        this.rules!.remove();
      }
    });
    this.context.listen(window, "scroll", this.schedule, {
      capture: true,
      passive: true,
    });

    this.context.port.onResize(this.schedule);

    // the text moved under the marks
    this.context.listen(
      this.context.root,
      "odr-pagination-change",
      this.schedule,
    );

    // a single-page layout shows another page, with no scroll
    this.context.listen(this.context.root, "odr-page-change", this.schedule);

    this.context.listen(this.context.root, "odr-chunk-filled", this.schedule);

    this.parts.highlight = {
      /// Marks under @p key, a CSS identifier, in @p mark's `color`: what its
      /// `resolve` answers each time the layer draws, `{ranges, caret, boxes}`,
      /// DOM ranges to tint, a collapsed range or null for a caret labelled
      /// with `label`, and boxes to outline (`outline`), the label on the
      /// first where there is no caret. Where none of that is in view, a
      /// marker on the edge points to `target`, an element, or to the edge
      /// `away` names; clicking it calls the mark's `reveal`. A changed `where`
      /// shows the label again for a while.
      set: (key, mark) => {
        let shown = this.marks.get(key);
        if (shown === undefined) {
          shown = this.create(key);
          this.marks.set(key, shown);
        }
        shown.resolve = mark.resolve;
        shown.reveal = mark.reveal || null;
        if (shown.color !== mark.color) {
          shown.color = mark.color;
          paint(shown.element, mark.color);
          paint(shown.label, mark.color);
          this.tintRules();
        }
        shown.label.textContent = mark.label || "";
        if (shown.where !== mark.where) {
          shown.where = mark.where;
          this.showLabel(shown);
        }
        this.schedule();
      },

      remove: (key) => {
        const shown = this.marks.get(key);
        if (shown === undefined) {
          return;
        }
        if (shown.fade !== null) {
          shown.fade();
        }
        shown.element.parentNode!.removeChild(shown.element);
        shown.marker.parentNode!.removeChild(shown.marker);
        shown.boxes.forEach((box) => {
          box.parentNode!.removeChild(box);
        });
        this.marks.delete(key);
        if (tints) {
          CSS.highlights.delete(this.nameOf(key));
        }
        this.tintRules();
      },

      keys: () => {
        return Array.from(this.marks.keys());
      },
    };
  }
}

define({
  name: "highlight",
  install(context) {
    new Highlights(context).start();
  },
});
