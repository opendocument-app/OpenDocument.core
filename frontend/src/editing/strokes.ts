// The lines of the pen, as the page draws them and as the eraser meets them.

import type { Stroke } from "../odr.ts";

export interface ScreenPoint {
  x: number;
  y: number;
}

export interface ErasableLine {
  frame: HTMLElement;
  points: ScreenPoint[];
}

/// How far from the pointer the eraser reaches, in pixels on the screen.
const ERASER_REACH = 8;

const SVG = "http://www.w3.org/2000/svg";

/// The frame the renderer draws around @p stroke, `{points, color, width}`:
/// `points` is `[x0, y0, x1, y1, ...]` in points from its layer's corner.
export function strokeFrame(stroke: Stroke) {
  const xs = stroke.points.filter((value, i) => i % 2 === 0);
  const ys = stroke.points.filter((value, i) => i % 2 === 1);
  const least = function (values: number[]) {
    return values.reduce((a, b) => Math.min(a, b));
  };
  const most = function (values: number[]) {
    return values.reduce((a, b) => Math.max(a, b));
  };
  const left = least(xs);
  const top = least(ys);
  // a smaller box is laid out as empty, and draws nothing
  const width = Math.max(most(xs) - left, 0.1);
  const height = Math.max(most(ys) - top, 0.1);
  const frame = document.createElement("div");
  frame.className = "odr-stroke";
  frame.setAttribute(
    "style",
    `position:absolute;left:${left}pt;top:${top}pt;width:${width}pt;height:${
      height
    }pt;stroke:${stroke.color};stroke-width:${
      stroke.width
    };stroke-linecap:round;stroke-linejoin:round;`,
  );
  const svg = frame.appendChild(document.createElementNS(SVG, "svg"));
  svg.setAttribute("overflow", "visible");
  svg.setAttribute("preserveAspectRatio", "none");
  svg.setAttribute("viewBox", `${left} ${top} ${width} ${height}`);
  svg.setAttribute(
    "style",
    "position:absolute;top:0;left:0;width:100%;height:100%;",
  );
  const path = svg.appendChild(document.createElementNS(SVG, "path"));
  path.setAttribute("d", strokePath(stroke.points));
  path.setAttribute("fill", "none");
  path.setAttribute("vector-effect", "non-scaling-stroke");
  return frame;
}

/// The svg path through @p points; one alone is repeated, and draws a dot.
export function strokePath(points: number[]) {
  let data = `M${points[0]} ${points[1]}`;
  for (let i = 2; i < points.length; i += 2) {
    data += `L${points[i]} ${points[i + 1]}`;
  }
  return points.length > 2 ? data : `${data}L${points[0]} ${points[1]}`;
}

/// Where @p event is on @p layer, in points from its corner.
export function layerPoint(layer: HTMLElement, event: MouseEvent) {
  const rect = layer.getBoundingClientRect();
  const zoom = rect.width / layer.offsetWidth || 1;
  return [
    (event.clientX - rect.left) / zoom - layer.clientLeft,
    (event.clientY - rect.top) / zoom - layer.clientTop,
  ].map((value) => Math.round(value * 75) / 100);
}

/// The strokes in @p layer, each `{frame, points}`, its points on the screen
/// no further apart than the eraser reaches.
export function linesIn(layer: HTMLElement): ErasableLine[] {
  return Array.from(
    layer.querySelectorAll<HTMLElement>(
      ".odr-stroke[data-odr-id], .odr-stroke[data-odr-source-id]",
    ),
    (frame) => {
      const path = frame.querySelector<SVGGeometryElement>("path, line")!;
      const matrix = path.getScreenCTM()!;
      const length = path.getTotalLength();
      const scale = Math.max(
        Math.hypot(matrix.a, matrix.b),
        Math.hypot(matrix.c, matrix.d),
      );
      const steps = Math.min(Math.ceil((length * scale) / ERASER_REACH), 10000);
      const points: ScreenPoint[] = [];
      for (let i = 0; i <= steps; ++i) {
        points.push(
          path
            .getPointAtLength(steps === 0 ? 0 : (length * i) / steps)
            .matrixTransform(matrix),
        );
      }
      return { frame, points };
    },
  );
}

/// Whether the eraser touches @p line on its way from @p from to @p to.
export function touches(
  line: ScreenPoint[],
  from: ScreenPoint,
  to: ScreenPoint,
) {
  const dx = to.x - from.x;
  const dy = to.y - from.y;
  const square = dx * dx + dy * dy;
  return line.some((point) => {
    let along =
      square === 0
        ? 0
        : ((point.x - from.x) * dx + (point.y - from.y) * dy) / square;
    along = Math.min(Math.max(along, 0), 1);
    return (
      Math.hypot(
        point.x - from.x - along * dx,
        point.y - from.y - along * dy,
      ) <= ERASER_REACH
    );
  });
}
