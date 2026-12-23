// The strokes of a stamp: where it goes and how a drag of it changes them.

import { extentOf } from "./geometry.ts";
import type { Box, Point, Size, StampShape } from "./types.ts";

interface Placement {
  x: number;
  y: number;
  scale: number;
}

/// Takes each coordinate `v` to `origin + (v - origin) * factor + shift`.
interface Adjustment {
  origin: number[];
  shift: number[];
  factor: number;
}

/// @p strokes moved to the origin. Throws where they are no strokes.
export function stampOf(strokes: number[][]): StampShape {
  const valid =
    Array.isArray(strokes) &&
    strokes.length > 0 &&
    strokes.every(
      (s) =>
        Array.isArray(s) &&
        s.length >= 2 &&
        s.length % 2 === 0 &&
        s.every((v) => typeof v === "number" && isFinite(v)),
    );
  if (!valid) {
    throw new Error("odr.annotation: a stamp is strokes of x, y pairs");
  }
  const box = extentOf(strokes);
  return {
    strokes: strokes.map((s) => s.map((v, i) => v - box[i % 2])),
    width: box[2] - box[0],
    height: box[3] - box[1],
  };
}

/// Where @p stamp goes for a drag from @p from to @p to on a page of @p size:
/// a tap's box centres it on the point at @p width, a dragged box fits it from
/// the corner the drag started at, and the page holds it whole.
export function placement(
  stamp: StampShape,
  from: Point,
  to: Point,
  size: Size,
  width: number,
): Placement {
  const pageWidth = size[0];
  const pageHeight = size[1];
  const dx = to[0] - from[0];
  const dy = to[1] - from[1];
  const tap = Math.abs(dx) < 4 && Math.abs(dy) < 4;
  // a box with no height to speak of states only a width, and so on
  let scale = tap
    ? Infinity
    : Math.min(
        Math.abs(dx) < 4 ? Infinity : Math.abs(dx) / stamp.width,
        Math.abs(dy) < 4 ? Infinity : Math.abs(dy) / stamp.height,
      );
  if (scale === Infinity) {
    scale = width / Math.max(stamp.width || stamp.height, 1e-6);
  }
  scale = Math.min(
    scale,
    pageWidth / Math.max(stamp.width, 1e-6),
    pageHeight / Math.max(stamp.height, 1e-6),
  );
  const w = stamp.width * scale;
  const h = stamp.height * scale;
  let x = tap ? from[0] - w / 2 : dx < 0 ? from[0] - w : from[0];
  let y = tap ? from[1] - h / 2 : dy < 0 ? from[1] - h : from[1];
  x = Math.max(0, Math.min(x, pageWidth - w));
  y = Math.max(0, Math.min(y, pageHeight - h));
  return { x, y, scale };
}

/// How a drag by @p by changes a stamp in @p box on a page of @p size: it moves,
/// or by a corner such as `se` it is sized from the opposite one, in
/// proportion. The page holds it whole either way. Null for one with no extent
/// to size.
export function adjustment(
  box: Box,
  size: number[],
  by: number[],
  corner: string | null,
): Adjustment | null {
  let origin = [0, 0];
  let shift = [0, 0];
  let factor = 1;
  if (corner === null) {
    shift = by.map((d, i) =>
      Math.max(-box[i], Math.min(d, size[i] - box[i + 2])),
    );
  } else {
    const right = corner.indexOf("e") !== -1;
    const bottom = corner.indexOf("s") !== -1;
    origin = [right ? box[0] : box[2], bottom ? box[1] : box[3]];
    const side = [
      (right ? box[2] : box[0]) - origin[0],
      (bottom ? box[3] : box[1]) - origin[1],
    ];
    const length = side[0] * side[0] + side[1] * side[1];
    if (length === 0) {
      return null;
    }
    factor = 1 + (by[0] * side[0] + by[1] * side[1]) / length;
    factor = Math.max(factor, 12 / Math.sqrt(length));
    side.forEach((d, i) => {
      if (d !== 0) {
        factor = Math.min(
          factor,
          (d > 0 ? size[i] - origin[i] : -origin[i]) / d,
        );
      }
    });
  }
  return { origin, shift, factor };
}

export function adjusted(strokes: number[][], change: Adjustment): number[][] {
  const origin = change.origin;
  return strokes.map((s) =>
    s.map(
      (v, i) =>
        origin[i % 2] +
        (v - origin[i % 2]) * change.factor +
        change.shift[i % 2],
    ),
  );
}
