// How a cell looks: reading its style, painting one, and the fill the dark
// theme shows for it.

import type { FormatStyle } from "../../page-api";
import { odr } from "../odr.ts";
import type { RowRun } from "../odr.ts";

export type SheetToggle = "bold" | "italic" | "underline" | "strikethrough";

/// The style a cell shows.
export interface CellStyle extends Record<SheetToggle, boolean> {
  color: string | null;
  size: string | null;
  fill: string | null;
  align: "left" | "center" | "right" | null;
}

/// The `style` attribute of an element at one time.
export interface StyledNode {
  node: HTMLElement;
  style: string | null;
}

type Triple = [number, number, number];

export function setAttribute(
  cell: Element,
  name: string,
  value: string | null,
) {
  if (value === null) {
    cell.removeAttribute(name);
  } else {
    cell.setAttribute(name, value);
  }
}
export const TOGGLES: string[] = [
  "bold",
  "italic",
  "underline",
  "strikethrough",
];
export const KEYS = TOGGLES.concat([
  "color",
  "size",
  "fill",
  "align",
]) as (keyof CellStyle)[];

/// `#rrggbb` for a computed `rgb(…)`, null for a transparent one.
function hexOf(computed: string) {
  const match = /^rgba?\((\d+),\s*(\d+),\s*(\d+)(?:,\s*([\d.]+))?\)$/.exec(
    computed,
  );
  if (match === null || (match[4] !== undefined && Number(match[4]) === 0)) {
    return null;
  }
  let hex = "#";
  for (let i = 1; i <= 3; ++i) {
    hex += `0${Number(match[i]).toString(16)}`.slice(-2);
  }
  return hex;
}

// `html::dark_fill`: the lightness mirrored in oklab into the band from
// the dark page to the lightest ground its text reads on, the hue kept.
function toLinear(c: number) {
  c /= 255;
  return c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
}

function toOklab(r: number, g: number, b: number): Triple {
  r = toLinear(r);
  g = toLinear(g);
  b = toLinear(b);
  const l = Math.cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
  const m = Math.cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
  const s = Math.cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
  return [
    0.2104542553 * l + 0.793617785 * m - 0.0040720468 * s,
    1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s,
    0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s,
  ];
}

function toLinearRgb(lab: Triple): Triple {
  const l = Math.pow(lab[0] + 0.3963377774 * lab[1] + 0.2158037573 * lab[2], 3);
  const m = Math.pow(lab[0] - 0.1055613458 * lab[1] - 0.0638541728 * lab[2], 3);
  const s = Math.pow(lab[0] - 0.0894841775 * lab[1] - 1.291485548 * lab[2], 3);
  return [
    4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
    -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
    -0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s,
  ];
}

function inGamut(rgb: Triple) {
  return rgb.every((c) => c >= -1e-9 && c <= 1 + 1e-9);
}

const PAGE = toOklab(0x16, 0x1b, 0x22);
const LIGHTEST = 0.5;

function darkFill(hex: string) {
  const source = toOklab(
    parseInt(hex.slice(1, 3), 16),
    parseInt(hex.slice(3, 5), 16),
    parseInt(hex.slice(5, 7), 16),
  );
  const t = 1 - source[0];
  let lab: Triple = [
    PAGE[0] + t * (LIGHTEST - PAGE[0]),
    PAGE[1] * (1 - t) + source[1],
    PAGE[2] * (1 - t) + source[2],
  ];
  if (!inGamut(toLinearRgb(lab))) {
    let low = 0;
    let high = 1;
    for (let i = 0; i < 20; ++i) {
      const mid = (low + high) / 2;
      if (inGamut(toLinearRgb([lab[0], lab[1] * mid, lab[2] * mid]))) {
        low = mid;
      } else {
        high = mid;
      }
    }
    lab = [lab[0], lab[1] * low, lab[2] * low];
  }
  return `#${toLinearRgb(lab)
    .map((c) => {
      c = c <= 0.0031308 ? c * 12.92 : 1.055 * Math.pow(c, 1 / 2.4) - 0.055;
      const byte = Math.round(Math.min(Math.max(c, 0), 1) * 255);
      return `0${byte.toString(16)}`.slice(-2);
    })
    .join("")}`;
}

/// The blocks a cell's text sits in, the cell itself where it writes its
/// string straight in.
function holdersOf(cell: HTMLElement): HTMLElement[] {
  const blocks = cell.querySelectorAll<HTMLElement>(":scope>x-p");
  return blocks.length > 0 ? Array.from(blocks) : [cell];
}

/// The style the cell shows, as the wire spells it; computed, so what the
/// hoisted classes give it counts.
export function styleOf(cell: HTMLElement): CellStyle {
  const text =
    cell.querySelector<HTMLElement>("x-s") ||
    cell.querySelector<HTMLElement>("x-p") ||
    cell;
  const computed = getComputedStyle(text);
  let lines = "";
  for (
    let node: HTMLElement | null = text;
    node !== null;
    node = node.parentElement
  ) {
    lines += ` ${getComputedStyle(node).textDecorationLine}`;
    if (node === cell) {
      break;
    }
  }
  const weight = computed.fontWeight;
  const px = parseFloat(computed.fontSize);
  // the dark sheet paints `--odr-dark-fill`, and `--odr-fill` keeps the
  // colour it stands for
  const cellStyle = getComputedStyle(cell);
  const stated = cellStyle.getPropertyValue("--odr-fill").trim();
  const align = getComputedStyle(holdersOf(cell)[0]).textAlign;
  return {
    bold: weight === "bold" || Number(weight) >= 600,
    italic: computed.fontStyle === "italic" || computed.fontStyle === "oblique",
    underline: lines.indexOf("underline") !== -1,
    strikethrough: lines.indexOf("line-through") !== -1,
    color: hexOf(computed.color),
    size: isNaN(px) ? null : `${String(Math.round(px * 75) / 100)}pt`,
    fill:
      stated === ""
        ? hexOf(cellStyle.backgroundColor)
        : /^#[0-9a-f]{6}$/i.test(stated)
          ? stated.toLowerCase()
          : null,
    align:
      align === "center"
        ? "center"
        : align === "right" || align === "end"
          ? "right"
          : align === "left" || align === "start"
            ? "left"
            : null,
  };
}

/// The colour each interned cell style states, by its class, which
/// `StyleRegistry` writes as `.c0.c0.c0`.
export function internedColors() {
  const colors = new Map<string, string>();
  document.querySelectorAll("style").forEach((element) => {
    // old WebViews give some elements no sheet
    if (element.sheet === null) {
      return;
    }
    (Array.from(element.sheet.cssRules) as CSSStyleRule[]).forEach((rule) => {
      const name = /^\.(\w+)\.\1\.\1$/.exec(rule.selectorText || "");
      if (name !== null && rule.style.color !== "") {
        colors.set(name[1], rule.style.color);
      }
    });
  });
  return colors;
}

/// The colour the text of @p cell states, null for automatic or none; the
/// computed one is also what a fill or the dark sheet makes of it.
export function statedColor(cell: HTMLElement, interned: Map<string, string>) {
  let node =
    cell.querySelector<HTMLElement>("x-s") ||
    cell.querySelector<HTMLElement>("x-p") ||
    cell;
  for (; ; node = node.parentElement!) {
    let color = node.style.color;
    for (let i = 0; i < node.classList.length && color === ""; ++i) {
      color = interned.get(node.classList[i]) || "";
    }
    if (color !== "") {
      return hexOf(color);
    }
    if (node === cell) {
      return null;
    }
  }
}

/// The `style` attribute of the cell and of each element in it, which is
/// all a format writes.
export function snapshot(cell: HTMLElement): StyledNode[] {
  return [cell]
    .concat(Array.from(cell.querySelectorAll<HTMLElement>("x-p,x-s")))
    .map((node) => ({ node, style: node.getAttribute("style") }));
}

export function restore(shot: StyledNode[]) {
  for (let i = 0; i < shot.length; ++i) {
    if (shot[i].style === null) {
      shot[i].node.removeAttribute("style");
    } else {
      shot[i].node.setAttribute("style", shot[i].style!);
    }
  }
}

/// Writes @p style onto the cell as the renderer would: the cell and every
/// run in it take the text keys, the blocks take the lines and the
/// alignment, and a fill carries the colour the dark sheet paints.
export function paintCell(cell: HTMLElement, style: FormatStyle) {
  const texts = [cell].concat(
    Array.from(cell.querySelectorAll<HTMLElement>("x-p,x-s")),
  );
  const runs = cell.querySelectorAll<HTMLElement>("x-s");
  const holders = holdersOf(cell);
  const shown = styleOf(cell);
  texts.forEach((node) => {
    if (style.bold !== undefined) {
      node.style.fontWeight = style.bold ? "bold" : "normal";
    }
    if (style.italic !== undefined) {
      node.style.fontStyle = style.italic ? "italic" : "normal";
    }
    if (style.color !== undefined) {
      node.style.color =
        style.color === null ? odr.editing.automaticColor(node) : style.color;
    }
    if (style.size !== undefined) {
      node.style.fontSize = style.size;
    }
  });
  if (style.underline !== undefined || style.strikethrough !== undefined) {
    const lines: string[] = [];
    if (style.underline !== undefined ? style.underline : shown.underline) {
      lines.push("underline");
    }
    if (
      style.strikethrough !== undefined
        ? style.strikethrough
        : shown.strikethrough
    ) {
      lines.push("line-through");
    }
    holders.forEach((node) => {
      node.style.textDecorationLine =
        lines.length === 0 ? "none" : lines.join(" ");
    });
    for (let i = 0; i < runs.length; ++i) {
      runs[i].style.textDecorationLine = "none";
    }
  }
  if (style.align !== undefined) {
    // null follows the value type, also after a later write changes it
    holders.concat(holders[0] === cell ? [] : [cell]).forEach((node) => {
      node.style.textAlign =
        style.align !== null
          ? style.align!
          : node === cell
            ? "var(--odr-align-by-type)"
            : "inherit";
    });
  }
  if (style.fill !== undefined) {
    const fill = style.fill === null ? "transparent" : style.fill;
    cell.style.backgroundColor = fill;
    if (style.fill === null) {
      cell.style.setProperty("--odr-auto-color", "inherit");
    } else {
      const rgb = parseInt(style.fill.slice(1), 16);
      const dark =
        299 * (rgb >> 16) + 587 * ((rgb >> 8) & 255) + 114 * (rgb & 255) <
        128000;
      cell.style.setProperty("--odr-auto-color", dark ? "#ffffff" : "initial");
    }
    cell.style.setProperty("--odr-fill", fill);
    cell.style.setProperty(
      "--odr-dark-fill",
      style.fill === null ? "transparent" : darkFill(style.fill),
    );
  }
}

const COLOR = /^#[0-9a-f]{6}$/i;
const SIZE = /^[0-9]*\.?[0-9]+(pt|px|in|cm|mm|pc)$/;

/// Whether @p style is one the op can carry.
export function valid(style: FormatStyle) {
  return Object.keys(style).every((key) => {
    const value = style[key as keyof FormatStyle];
    if (TOGGLES.indexOf(key) !== -1) {
      return typeof value === "boolean";
    }
    if (key === "color" || key === "fill") {
      return value === null || COLOR.test(value as string);
    }
    if (key === "size") {
      return SIZE.test(value as string);
    }
    if (key === "align") {
      return (
        value === null ||
        value === "left" ||
        value === "center" ||
        value === "right"
      );
    }
    return false;
  });
}

/// @p rows as runs of neighbours, the last one first, so that deleting one
/// moves none of the others.
export function runsOf(rows: number[]) {
  const runs: RowRun[] = [];
  rows
    .slice()
    .sort((one, other) => other - one)
    .forEach((row) => {
      const run = runs[runs.length - 1];
      if (run !== undefined && run.index === row + 1) {
        run.index = row;
        run.count += 1;
      } else {
        runs.push({ index: row, count: 1 });
      }
    });
  return runs;
}
