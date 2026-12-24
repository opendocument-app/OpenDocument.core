// The armed tool, what it draws with and the options.

import type {
  AnnotationColor,
  AnnotationOptions,
  AnnotationStyle,
  AnnotationTool,
  MarkupType,
  Stamp,
} from "../../page-api";
import { copyArrays } from "./copy.ts";
import { stampOf } from "./stamp-shape.ts";
import type { StampShape } from "./types.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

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

export class Tools extends Part<Annotations> {
  tool: AnnotationTool | null = null;
  color: AnnotationColor = [1, 0.9, 0.2];
  width = 2;

  // what `setStamp` holds: strokes moved to the origin, and their extent
  stamp: StampShape | null = null;

  /// Gesture policy, the viewer's to set. `inkPointerTypes` null takes any.
  readonly options: AnnotationOptions = {
    markOnSelection:
      this.context.root.getAttribute(
        "data-odr-annotation-mark-on-selection",
      ) === "true",
    inkPointerTypes: null,
    touchAction: "none",
    overscrollBehavior: "contain",
    /// How wide the eraser reaches, in points.
    eraserWidth: 12,
    /// The width in points a stamp takes where a tap places it.
    stampWidth: 144,
  };

  readonly arm = (value: AnnotationTool | null) => {
    known(value);
    if (value === "stamp" && !this.stamp) {
      throw new Error("odr.annotation: no stamp is set");
    }
    const before = this.tool;
    this.tool = value || null;
    if (this.tool !== null) {
      this.owner.handles.select(null);
    }
    const drawing = takesPointer(this.tool);
    this.owner.pageBoxes.pages().forEach((page) => {
      page.classList.toggle("an-draw", drawing);
    });
    this.context.outer.classList.toggle("an-drawing", drawing);
    if (this.tool !== before) {
      this.context.emit("onAnnotationToolChange", { tool: this.tool });
    }
  };

  readonly setColor = (value: AnnotationColor) => {
    this.color = rgbOf(value);
  };

  readonly setWidth = (value: number) => {
    this.width = widthOf(value);
  };

  applyStyle(style?: AnnotationStyle | null) {
    if (style && style.color) {
      this.setColor(style.color);
    }
    if (style && style.width !== undefined) {
      this.setWidth(style.width);
    }
  }

  readonly setStamp = (value: Stamp | null) => {
    if (value === null || value === undefined) {
      this.stamp = null;
      if (this.tool === "stamp") {
        this.arm(null);
      }
      return;
    }
    this.stamp = stampOf(value.strokes);
  };

  applyOptions() {
    const outer = this.context.outer;
    this.context.setStyle(outer, "--odr-an-touch", this.options.touchAction);
    this.context.setStyle(
      outer,
      "--odr-an-overscroll",
      this.options.overscrollBehavior,
    );
  }

  readonly setOptions = (value: Partial<AnnotationOptions> | null) => {
    const keys = Object.keys(value || {}) as (keyof AnnotationOptions)[];
    keys.forEach((key) => {
      if (!Object.prototype.hasOwnProperty.call(this.options, key)) {
        throw new Error(`odr.annotation: unknown option ${key}`);
      }
    });
    keys.forEach(<K extends keyof AnnotationOptions>(key: K) => {
      this.options[key] = copyArrays(value![key]!);
    });
    this.applyOptions();
  };
}
