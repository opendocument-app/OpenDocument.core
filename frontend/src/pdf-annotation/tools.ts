// The armed tool, what it draws with and the options.

import type {
  AnnotationColor,
  AnnotationOptions,
  AnnotationStyle,
  AnnotationTool,
  MarkupType,
  Stamp,
} from "../../page-api";
import { odr } from "../odr.ts";
import { copyArrays } from "./copy.ts";
import { select } from "./handles.ts";
import { pages } from "./page-boxes.ts";
import { stampOf } from "./stamp-shape.ts";
import type { StampShape } from "./types.ts";

export let tool: AnnotationTool | null = null;
export let color: AnnotationColor = [1, 0.9, 0.2];
export let width = 2;
// what `setStamp` holds: strokes moved to the origin, and their extent
export let stamp: StampShape | null = null;

/// Gesture policy, the viewer's to set. `inkPointerTypes` null takes any.
export const options: AnnotationOptions = {
  markOnSelection:
    document.body.getAttribute("data-odr-annotation-mark-on-selection") ===
    "true",
  inkPointerTypes: null,
  touchAction: "none",
  overscrollBehavior: "contain",
  /// How wide the eraser reaches, in points.
  eraserWidth: 12,
  /// The width in points a stamp takes where a tap places it.
  stampWidth: 144,
};

/// Whether @p type works under the pointer rather than on a selection.
export function takesPointer(
  type: AnnotationTool | null,
): type is Exclude<AnnotationTool, MarkupType> {
  return type === "ink" || type === "stamp" || type === "eraser";
}

const MARKS: AnnotationTool[] = [
  "highlight",
  "underline",
  "strikeOut",
  "squiggly",
];

export function known(type: AnnotationTool | null) {
  if (type && MARKS.indexOf(type) === -1 && !takesPointer(type)) {
    throw new Error(`odr.annotation: unknown tool ${type}`);
  }
}

export function arm(value: AnnotationTool | null) {
  known(value);
  if (value === "stamp" && !stamp) {
    throw new Error("odr.annotation: no stamp is set");
  }
  const before = tool;
  tool = value || null;
  if (tool !== null) {
    select(null);
  }
  const drawing = takesPointer(tool);
  pages().forEach((page) => {
    page.classList.toggle("an-draw", drawing);
  });
  document.documentElement.classList.toggle("an-drawing", drawing);
  if (tool !== before && typeof odr.onAnnotationToolChange === "function") {
    odr.onAnnotationToolChange({ tool });
  }
}

export function rgbOf(value: AnnotationColor): AnnotationColor {
  const rgb = value.slice(0, 3).map(Number);
  if (rgb.length < 3 || !rgb.every(isFinite)) {
    throw new Error("odr.annotation: a color is three numbers");
  }
  return rgb as AnnotationColor;
}

function widthOf(value: number): number {
  const points = Number(value);
  if (value === null || !isFinite(points) || points < 0) {
    throw new Error("odr.annotation: a width is a number of points");
  }
  return points;
}

export function setColor(value: AnnotationColor) {
  color = rgbOf(value);
}

export function setWidth(value: number) {
  width = widthOf(value);
}

export function applyStyle(style?: AnnotationStyle | null) {
  if (style && style.color) {
    setColor(style.color);
  }
  if (style && style.width !== undefined) {
    setWidth(style.width);
  }
}

export function setStamp(value: Stamp | null) {
  if (value === null || value === undefined) {
    stamp = null;
    if (tool === "stamp") {
      arm(null);
    }
    return;
  }
  stamp = stampOf(value.strokes);
}

export function applyOptions() {
  const style = document.documentElement.style;
  style.setProperty("--odr-an-touch", options.touchAction);
  style.setProperty("--odr-an-overscroll", options.overscrollBehavior);
}

export function setOptions(value: Partial<AnnotationOptions> | null) {
  const keys = Object.keys(value || {}) as (keyof AnnotationOptions)[];
  keys.forEach((key) => {
    if (!Object.prototype.hasOwnProperty.call(options, key)) {
      throw new Error(`odr.annotation: unknown option ${key}`);
    }
  });
  keys.forEach(<K extends keyof AnnotationOptions>(key: K) => {
    options[key] = copyArrays(value![key]!);
  });
  applyOptions();
}
