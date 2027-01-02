// How a cell looks: reading its style, and painting one.

import { automaticOn, hexOf } from "../colors.ts";
import { decorationLines, isBold, isItalic, setOrRemove } from "../dom.ts";
import type { FormatStyle } from "../../page-api";
import { darkFill } from "./dark-fill.ts";

export type SheetToggle = "bold" | "italic" | "underline" | "strikethrough";

/// The style a cell shows.
export interface CellStyle extends Record<SheetToggle, boolean> {
  color: string | null;
  size: string | null;
  fill: string | null;
  align: "left" | "center" | "right" | "justify" | null;
}

/// The `style` attribute of an element at one time.
export interface StyledNode {
  node: HTMLElement;
  style: string | null;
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

/// The blocks a cell's text sits in, the cell itself where it writes its
/// string straight in.
function holdersOf(cell: HTMLElement): HTMLElement[] {
  const blocks = cell.querySelectorAll<HTMLElement>(":scope>x-p");
  return blocks.length > 0 ? Array.from(blocks) : [cell];
}

/// The alignment a `text-align` of @p value shows, null for one the op has no
/// word for.
function alignOf(value: string): CellStyle["align"] {
  switch (value) {
    case "center":
    case "justify":
      return value;
    case "right":
    case "end":
      return "right";
    case "left":
    case "start":
      return "left";
    default:
      return null;
  }
}

/// The style the cell shows, as the wire spells it; computed, so what the
/// hoisted classes give it counts.
export function styleOf(cell: HTMLElement): CellStyle {
  const text =
    cell.querySelector<HTMLElement>("x-s") ??
    cell.querySelector<HTMLElement>("x-p") ??
    cell;
  const computed = getComputedStyle(text);
  let lines = "";
  for (
    let node: HTMLElement | null = text;
    node !== null;
    node = node.parentElement
  ) {
    lines += ` ${decorationLines(getComputedStyle(node))}`;
    if (node === cell) {
      break;
    }
  }
  const px = parseFloat(computed.fontSize);
  // the dark sheet paints `--odr-dark-fill`, and `--odr-fill` keeps the
  // colour it stands for
  const cellStyle = getComputedStyle(cell);
  const stated = cellStyle.getPropertyValue("--odr-fill").trim();
  return {
    bold: isBold(computed),
    italic: isItalic(computed),
    underline: lines.includes("underline"),
    strikethrough: lines.includes("line-through"),
    color: hexOf(computed.color),
    size: isNaN(px) ? null : `${String(Math.round(px * 75) / 100)}pt`,
    fill:
      stated === ""
        ? hexOf(cellStyle.backgroundColor)
        : /^#[0-9a-f]{6}$/i.test(stated)
          ? stated.toLowerCase()
          : null,
    align: alignOf(getComputedStyle(holdersOf(cell)[0]).textAlign),
  };
}

/// What each interned cell style states, by its class, which `StyleRegistry`
/// writes as `.odr-document .c0.c0.c0`.
export type InternedStyles = Map<string, CSSStyleDeclaration>;

export function internedStyles(styles: HTMLStyleElement[]): InternedStyles {
  const interned: InternedStyles = new Map();
  styles.forEach((element) => {
    // old WebViews give some elements no sheet
    if (element.sheet === null) {
      return;
    }
    (Array.from(element.sheet.cssRules) as CSSStyleRule[]).forEach((rule) => {
      const name = /^\.odr-document[\w-]* \.([\w-]+)\.\1\.\1$/.exec(
        rule.selectorText || "",
      );
      if (name !== null) {
        interned.set(name[1], rule.style);
      }
    });
  });
  return interned;
}

/// What the closest of @p node and the elements around it in @p cell states of
/// @p property, "" for none.
function statedOf(
  node: HTMLElement,
  cell: HTMLElement,
  property: "color" | "textAlign",
  interned: InternedStyles,
) {
  for (; ; node = node.parentElement!) {
    let value = node.style[property];
    for (let i = 0; i < node.classList.length && value === ""; ++i) {
      value = interned.get(node.classList[i])?.[property] ?? "";
    }
    if ((value !== "" && value !== "inherit") || node === cell) {
      return value;
    }
  }
}

/// The colour the text of @p cell states, null for automatic or none; the
/// computed one is also what a fill or the dark sheet makes of it.
export function statedColor(cell: HTMLElement, interned: InternedStyles) {
  const text =
    cell.querySelector<HTMLElement>("x-s") ??
    cell.querySelector<HTMLElement>("x-p") ??
    cell;
  return hexOf(statedOf(text, cell, "color", interned));
}

/// The alignment @p cell states, null where it follows the type of its value.
export function statedAlign(cell: HTMLElement, interned: InternedStyles) {
  return alignOf(statedOf(holdersOf(cell)[0], cell, "textAlign", interned));
}

/// The `style` attribute of the cell and of each element in it, which is
/// all a format writes.
export function snapshot(cell: HTMLElement): StyledNode[] {
  return [cell]
    .concat(Array.from(cell.querySelectorAll<HTMLElement>("x-p,x-s")))
    .map((node) => ({ node, style: node.getAttribute("style") }));
}

export function restore(shot: StyledNode[]) {
  for (const one of shot) {
    setOrRemove(one.node, "style", one.style);
  }
}

/// Writes @p style onto the cell as the renderer would: the cell and every
/// run in it take the text keys, the blocks take the lines and the
/// alignment, and a fill carries the colour the dark sheet paints.
export function paintCell(
  cell: HTMLElement,
  style: FormatStyle,
  automaticColor: (node: Element) => string,
) {
  const texts = [cell].concat(
    Array.from(cell.querySelectorAll<HTMLElement>("x-p,x-s")),
  );
  const runs = cell.querySelectorAll<HTMLElement>("x-s");
  const holders = holdersOf(cell);
  texts.forEach((node) => {
    if (style.bold !== undefined) {
      node.style.fontWeight = style.bold ? "bold" : "normal";
    }
    if (style.italic !== undefined) {
      node.style.fontStyle = style.italic ? "italic" : "normal";
    }
    if (style.color !== undefined) {
      node.style.color = style.color ?? automaticColor(node);
    }
    if (style.size !== undefined) {
      node.style.fontSize = style.size;
    }
  });
  if (style.underline !== undefined || style.strikethrough !== undefined) {
    // read only here: between writes it lays the page out for every cell
    const shown = styleOf(cell);
    const lines: string[] = [];
    if (style.underline ?? shown.underline) {
      lines.push("underline");
    }
    if (style.strikethrough ?? shown.strikethrough) {
      lines.push("line-through");
    }
    holders.forEach((node) => {
      node.style.textDecorationLine =
        lines.length === 0 ? "none" : lines.join(" ");
    });
    for (const run of runs) {
      run.style.textDecorationLine = "none";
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
    const fill = style.fill ?? "transparent";
    cell.style.backgroundColor = fill;
    if (style.fill === null) {
      cell.style.setProperty("--odr-auto-color", "inherit");
    } else {
      cell.style.setProperty("--odr-auto-color", automaticOn(style.fill));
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
    if (TOGGLES.includes(key)) {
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
        value === "right" ||
        value === "justify"
      );
    }
    return false;
  });
}
