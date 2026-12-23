// The svg paths and colours of the marks.

import type { AnnotationColor, MarkupType } from "../../page-api";
import type { Box } from "./types.ts";

export function css(c: AnnotationColor): string {
  return `rgb(${c
    .map((v) => Math.round(Math.max(0, Math.min(1, v)) * 255))
    .join(",")})`;
}

export function inkPath(strokes: number[][]): string {
  return strokes
    .map((s) => {
      let d = `M ${s[0]} ${s[1]}`;
      for (let i = 2; i < s.length; i += 2) {
        d += ` L ${s[i]} ${s[i + 1]}`;
      }
      return d;
    })
    .join(" ");
}

/// The shape one covered box gets, in page-box points.
export function barPath(type: MarkupType): (box: Box) => string {
  return function (b) {
    const h = b[3] - b[1];
    if (type === "highlight") {
      return rect(b[0], b[1], b[2] - b[0], h);
    }
    // `b[3]` is the bottom of the glyph boxes, so an underline and a
    // squiggle hang below it. A strike-out is the one meant to cross.
    if (type === "underline") {
      return rect(b[0], b[3], b[2] - b[0], Math.max(h / 16, 0.5));
    }
    if (type === "strikeOut") {
      return rect(b[0], b[1] + h / 2, b[2] - b[0], Math.max(h / 16, 0.5));
    }
    const step = Math.max(h / 8, 1);
    let d = `M ${b[0]} ${b[3]}`;
    let up = true;
    for (let x = b[0] + step; x < b[2]; x += step, up = !up) {
      d += ` L ${x} ${up ? b[3] + step : b[3]}`;
    }
    return d;
  };
}

function rect(x: number, y: number, w: number, h: number): string {
  return `M ${x} ${y} h ${w} v ${h} h ${-w} Z`;
}
