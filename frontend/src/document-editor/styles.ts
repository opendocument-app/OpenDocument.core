// The style of a run and of a paragraph: what it shows, and stating it.

import { firstFamily } from "../fonts/font-family.ts";
import type { Alignment, FormatStyle, SelectionStyle } from "../../page-api";
import { idOf, indentOf } from "./model.ts";
import type { Step } from "./steps.ts";
import { centimetres, hexOf, pixels } from "./values.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

export type TextKey =
  | "bold"
  | "italic"
  | "underline"
  | "strikethrough"
  | "highlight"
  | "color"
  | "size"
  | "font"
  | "position";

/// The `style` of a `setTextStyle`.
export type TextStyle = Pick<FormatStyle, TextKey>;

/// The style a run shows.
export type ShownTextStyle = Required<Pick<SelectionStyle, TextKey>>;

/// The `style` of a `setParagraphStyle`.
export interface ParagraphStyle {
  align?: Alignment;
  indent?: string | null;
  firstLine?: string | null;
}

/// Copies `key` of @p from to @p to.
export function copyKey<T, K extends keyof T>(to: T, from: T, key: K) {
  to[key] = from[key];
}

// the values of `align`, which `setParagraphStyle` carries
export const alignments: Alignment[] = ["left", "center", "right", "justify"];

/// The first family of a computed `font-family`, unquoted.
function familyOf(computed: string) {
  return firstFamily(computed);
}

/// Where @p run sits against the baseline: `vertical-align` is not
/// inherited, so a wrapper up to the paragraph may state it.
function positionOf(run: Element) {
  let at: Element | null = run;
  for (; at !== null && at.tagName !== "X-P"; at = at.parentElement) {
    const align = window.getComputedStyle(at).verticalAlign;
    if (align === "super" || align === "sub") {
      return align;
    }
  }
  return "normal";
}

/// The alignment @p paragraph shows, as the wire spells it; `start` and
/// `end` resolved against its direction.
export function alignOf(paragraph: Element): Alignment | null {
  const computed = window.getComputedStyle(paragraph);
  const align = computed.textAlign;
  const rtl = computed.direction === "rtl";
  if (align === "start") {
    return rtl ? "right" : "left";
  }
  if (align === "end") {
    return rtl ? "left" : "right";
  }
  return !alignments.includes(align as Alignment) ? null : (align as Alignment);
}

// the first-line indent of a paragraph whose style does not show it, empty for
// none; the renderer writes it for the ops alone
export const FIRST_LINE = "data-odr-first-line";

/// The first-line indent @p paragraph states, null for none.
function firstLineOf(paragraph: HTMLElement) {
  if (paragraph.hasAttribute(FIRST_LINE)) {
    return paragraph.getAttribute(FIRST_LINE) || null;
  }
  return paragraph.style.textIndent === ""
    ? null
    : centimetres(pixels(window.getComputedStyle(paragraph).textIndent, 0));
}

/// Puts @p element's `style` attribute back to @p before.
function restoreStyle(element: Element, before: string | null) {
  // Chrome serialises a declaration set through `style` into an empty
  // attribute after a bare `removeAttribute`, so it is stated first
  element.setAttribute("style", before ?? "");
  if (before === null) {
    element.removeAttribute("style");
  }
}

/// States @p style on @p paragraph as `translate_paragraph_style` writes
/// it, a null `indent` or `firstLine` taking its own away; undo puts the
/// attribute back as it was.
export function setParagraphStyle(
  paragraph: HTMLElement,
  style: ParagraphStyle,
): Step {
  const before = paragraph.getAttribute("style");
  const unshown = paragraph.getAttribute(FIRST_LINE);
  const from: ParagraphStyle = {};
  if (style.align !== undefined) {
    from.align = alignOf(paragraph) || "left";
  }
  if (style.indent !== undefined) {
    from.indent =
      paragraph.style.marginLeft === ""
        ? null
        : centimetres(indentOf(paragraph));
  }
  if (style.firstLine !== undefined) {
    from.firstLine = firstLineOf(paragraph);
  }
  return {
    ops: [
      {
        op: "setParagraphStyle",
        id: idOf(paragraph),
        from,
        style,
      },
    ],
    apply() {
      if (style.align !== undefined) {
        paragraph.style.textAlign = style.align;
      }
      if (style.indent !== undefined) {
        paragraph.style.marginLeft = style.indent ?? "";
      }
      if (style.firstLine !== undefined) {
        if (unshown === null) {
          paragraph.style.textIndent = style.firstLine ?? "";
        } else {
          paragraph.setAttribute(FIRST_LINE, style.firstLine ?? "");
        }
      }
    },
    revert() {
      restoreStyle(paragraph, before);
      if (unshown !== null) {
        paragraph.setAttribute(FIRST_LINE, unshown);
      }
    },
  };
}

export class Styles extends Part<TextEditor> {
  /// The style @p run shows, as the wire spells it; computed, so what a
  /// wrapper or the paragraph gives it counts.
  styleOf(run: Element): ShownTextStyle {
    const computed = window.getComputedStyle(run);
    const weight = computed.fontWeight;
    const lines = computed.textDecorationLine || computed.textDecoration || "";
    // the size the document states, not the one `odr.setTextScale` shows
    const px =
      parseFloat(computed.fontSize) /
      (this.api.getTextScale ? this.api.getTextScale() : 1);
    return {
      font: familyOf(computed.fontFamily),
      position: positionOf(run),
      bold: weight === "bold" || weight === "bolder" || Number(weight) >= 600,
      italic:
        computed.fontStyle === "italic" || computed.fontStyle === "oblique",
      underline: lines.includes("underline"),
      strikethrough: lines.includes("line-through"),
      highlight: hexOf(computed.backgroundColor),
      color: hexOf(computed.color),
      size: isNaN(px) ? null : `${String(Math.round(px * 75) / 100)}pt`,
    };
  }

  /// The colour @p run states or takes from what it is in, null for automatic
  /// or none; the computed one is also what a highlight, a link or the dark
  /// sheet makes of it. Where null gives a link's colour back, an automatic
  /// one is the black or white it shows.
  private statedColor(run: HTMLElement) {
    for (
      let at: HTMLElement | null = run;
      at !== null && at !== this.owner.model.root;
      at = at.parentElement
    ) {
      const color = at.style.color;
      if (
        color.startsWith("var(") &&
        run.closest("a") !== null &&
        this.parts.editing.automaticColor(run) === "inherit"
      ) {
        const shown =
          getComputedStyle(run).getPropertyValue("--odr-auto-color");
        return shown.trim() === "#ffffff" ? "#ffffff" : "#000000";
      }
      if (color !== "") {
        return hexOf(color);
      }
    }
    return null;
  }

  /// States @p style on @p run as the renderer writes it; undo puts the
  /// attribute back as it was.
  setRunStyle(run: HTMLElement, style: TextStyle): Step {
    const before = run.getAttribute("style");
    const shown = this.styleOf(run);
    shown.color = this.statedColor(run);
    // the dark sheet shows none
    shown.highlight = hexOf(run.style.backgroundColor);
    const from: Partial<ShownTextStyle> = {};
    for (const key of Object.keys(style)) {
      copyKey(from, shown, key as TextKey);
    }
    // the wire has no unsized run
    if (from.size === null) {
      from.size = "12pt";
    }
    return {
      ops: [{ op: "setTextStyle", id: idOf(run), from, style }],
      apply: () => {
        this.paint(run, style);
      },
      revert() {
        restoreStyle(run, before);
      },
    };
  }

  /// Writes @p style into @p run's `style` attribute as `translate_text_style`
  /// does: one `text-decoration` for both lines, none for a highlight removed.
  private paint(run: HTMLElement, style: TextStyle) {
    const css = run.style;
    if (style.bold !== undefined) {
      css.fontWeight = style.bold ? "bold" : "normal";
    }
    if (style.italic !== undefined) {
      css.fontStyle = style.italic ? "italic" : "normal";
    }
    if (style.underline !== undefined || style.strikethrough !== undefined) {
      const shown = this.styleOf(run);
      const underline = style.underline ?? shown.underline;
      const strikethrough = style.strikethrough ?? shown.strikethrough;
      const lines = [];
      if (underline) {
        lines.push("underline");
      }
      if (strikethrough) {
        lines.push("line-through");
      }
      if (lines.length === 0) {
        css.removeProperty("text-decoration");
      } else {
        css.textDecoration = lines.join(" ");
      }
    }
    if (style.color === null) {
      css.color = this.parts.editing.automaticColor(run);
    } else if (style.color !== undefined) {
      css.color = style.color;
    }
    if (style.highlight !== undefined) {
      if (style.highlight === null) {
        css.removeProperty("background-color");
        css.removeProperty("--odr-auto-color");
      } else {
        css.backgroundColor = style.highlight;
        const rgb = parseInt(style.highlight.slice(1), 16);
        const dark =
          299 * (rgb >> 16) + 587 * ((rgb >> 8) & 255) + 114 * (rgb & 255) <
          128000;
        css.setProperty("--odr-auto-color", dark ? "#ffffff" : "initial");
      }
    }
    if (style.size !== undefined) {
      css.fontSize = style.size;
    }
    if (style.font !== undefined) {
      css.fontFamily = `"${style.font.replace(/["\\]/g, "\\$&")}"`;
    }
    if (style.position !== undefined) {
      css.verticalAlign =
        style.position === "normal" ? "baseline" : style.position;
    }
  }
}
