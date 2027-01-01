// Turns, extents and distances, in page-box points.

import type { Box, PendingMark, Point, SavedMark } from "./types.ts";

export function quarterTurns(degrees: number): number {
  return (((degrees / 90) % 4) + 4) % 4;
}

export function turnTransform(
  q: number,
  width: string,
  height: string,
): string {
  return [
    "",
    `translateX(${height}) rotate(90deg)`,
    `translate(${width}, ${height}) rotate(180deg)`,
    `translateY(${width}) rotate(270deg)`,
  ][q];
}

/// A point of a page as shown, after @p q quarter turns clockwise, on the
/// page as rendered, @p w by @p h.
export function unturned(p: Point, q: number, w: number, h: number): Point {
  const turned: Point[] = [
    [p[0], p[1]],
    [p[1], h - p[0]],
    [w - p[0], h - p[1]],
    [w - p[1], p[0]],
  ];
  return turned[q];
}

/// `[left, top, right, bottom]` of @p strokes. A signature runs to many
/// thousand points, too many to spread.
export function extentOf(strokes: number[][]): Box {
  const box: Box = [Infinity, Infinity, -Infinity, -Infinity];
  strokes.forEach((s) => {
    for (let i = 0; i < s.length; i += 2) {
      box[0] = Math.min(box[0], s[i]);
      box[1] = Math.min(box[1], s[i + 1]);
      box[2] = Math.max(box[2], s[i]);
      box[3] = Math.max(box[3], s[i + 1]);
    }
  });
  return box;
}

/// How far @p p is from the segment @p a to @p b.
function pointDistance(p: Point, a: Point, b: Point): number {
  const dx = b[0] - a[0];
  const dy = b[1] - a[1];
  const length = dx * dx + dy * dy;
  let t = length ? ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / length : 0;
  t = Math.max(0, Math.min(1, t));
  return Math.hypot(a[0] + t * dx - p[0], a[1] + t * dy - p[1]);
}

/// Which side of the line @p a to @p b the point @p p is on, by its sign.
function side(a: Point, b: Point, p: Point): number {
  return (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0]);
}

function segmentDistance(a: Point, b: Point, c: Point, d: Point): number {
  if (side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0) {
    return 0;
  }
  return Math.min(
    pointDistance(a, c, d),
    pointDistance(b, c, d),
    pointDistance(c, a, b),
    pointDistance(d, a, b),
  );
}

/// Whether an eraser that reaches @p reach far touches @p mark on its way from
/// @p a to @p b.
export function touches(
  mark: PendingMark | SavedMark,
  a: Point,
  b: Point,
  reach: number,
): boolean {
  if (mark.type === "ink") {
    reach += mark.width / 2;
    return mark.strokes.some((s) => {
      for (let i = 0; i < s.length; i += 2) {
        // a stroke of one point is a dot
        const j = Math.min(i + 2, s.length - 2);
        if (
          segmentDistance(a, b, [s[i], s[i + 1]], [s[j], s[j + 1]]) <= reach
        ) {
          return true;
        }
      }
      return false;
    });
  }
  return mark.boxes.some((box) => {
    const corners: Point[] = [
      [box[0], box[1]],
      [box[2], box[1]],
      [box[2], box[3]],
      [box[0], box[3]],
    ];
    return (
      (a[0] >= box[0] && a[0] <= box[2] && a[1] >= box[1] && a[1] <= box[3]) ||
      corners.some(
        (corner, i) =>
          segmentDistance(a, b, corner, corners[(i + 1) % 4]) <= reach,
      )
    );
  });
}
