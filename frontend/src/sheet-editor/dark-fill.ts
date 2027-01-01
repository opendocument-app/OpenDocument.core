// The fill the dark theme shows, as `html::dark_fill` computes it: the lightness
// mirrored in oklab between the page and the lightest readable ground, hue kept.

type Triple = [number, number, number];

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

/// The colour the dark page paints for the fill @p hex.
export function darkFill(hex: string) {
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
