// Values as the wire spells them.

import { hexOf } from "../colors.ts";

/// @p text without the characters XML cannot hold.
export function storable(text: string) {
  return text
    .replace(/[\v\f]/g, " ")
    .replace(/[\0-\x08\x0e-\x1f\u{d800}-\u{dfff}\u{fffe}\u{ffff}]/gu, "");
}

/// `#rrggbb` for what a computed fill shows over @p under, null for a
/// transparent one.
export function hexOver(computed: string, under: string) {
  const hex = hexOf(computed);
  const alpha = /^rgba\(.*,\s*([\d.]+)\)$/.exec(computed);
  if (hex === null || alpha === null) {
    return hex;
  }
  let shown = "#";
  for (let at = 1; at < 7; at += 2) {
    const below = parseInt(under.slice(at, at + 2), 16);
    const above = parseInt(hex.slice(at, at + 2), 16);
    const mixed = Math.round(below + (above - below) * Number(alpha[1]));
    shown += `0${mixed.toString(16)}`.slice(-2);
  }
  return shown;
}

/// How light `#rrggbb` is, from 0 for black to 1 for white, as WCAG counts it.
export function luminance(hex: string) {
  const linear = (at: number) => {
    const value = parseInt(hex.slice(at, at + 2), 16) / 255;
    return value <= 0.04045 ? value / 12.92 : ((value + 0.055) / 1.055) ** 2.4;
  };
  return 0.2126 * linear(1) + 0.7152 * linear(3) + 0.0722 * linear(5);
}

// CSS pixels per unit of the lengths the renderer writes
const pixelsPer: Record<string, number> = {
  px: 1,
  in: 96,
  cm: 96 / 2.54,
  mm: 96 / 25.4,
  q: 96 / 101.6,
  pt: 96 / 72,
  pc: 16,
};

/// The CSS @p length in pixels, @p fallback where it is no fixed one.
export function pixels(length: string, fallback: number) {
  const match = /^(-?[0-9.]+)([a-z]+)$/.exec(length);
  return match !== null && pixelsPer[match[2]] !== undefined
    ? parseFloat(match[1]) * pixelsPer[match[2]]
    : fallback;
}

/// @p px CSS pixels in centimetres, as `setFrameBox` takes them.
export function centimetres(px: number) {
  return `${String(Math.round((px * 2540) / 96) / 1000)}cm`;
}

/// Whether @p value is a whole number from @p least to @p most.
export function isCount(
  value: unknown,
  least: number,
  most: number,
): value is number {
  const count = value as number;
  return Number.isInteger(count) && count >= least && count <= most;
}

export const FIXED_LENGTH = /^-?(\d+(\.\d+)?|\.\d+)(cm|mm|in|pt|pc|px)$/;
