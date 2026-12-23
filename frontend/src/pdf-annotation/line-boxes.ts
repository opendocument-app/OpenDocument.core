// The boxes of a selection, joined to one per line.

import type { ClientBox } from "./types.ts";

/// @p box grown to the glyphs it stands over. The selection layer states one
/// em of a substituted font, and a descender falls out of it, so a mark that
/// takes that box alone cuts the tails off the text it marks.
export function overInk(
  box: ClientBox,
  glyphs: ClientBox[],
): [top: number, bottom: number] {
  let top = box.top;
  let bottom = box.bottom;
  const reach = (box.bottom - box.top) / 2;
  for (let i = 0; i < glyphs.length; ++i) {
    const g = glyphs[i];
    if (g.right <= box.left || g.left >= box.right) {
      continue;
    }
    const middle = (g.top + g.bottom) / 2;
    if (middle < box.top - reach || middle > box.bottom + reach) {
      continue;
    }
    top = Math.min(top, g.top);
    bottom = Math.max(bottom, g.bottom);
  }
  return [top, bottom];
}

/// Whether two client boxes touch on one line: lines set tight overlap a
/// little too.
function touch(a: ClientBox, b: ClientBox): boolean {
  const shared = Math.min(a.bottom, b.bottom) - Math.max(a.top, b.top);
  return (
    a.left - b.right < 0.6 &&
    b.left - a.right < 0.6 &&
    shared > Math.min(a.bottom - a.top, b.bottom - b.top) / 2
  );
}

/// Client boxes of one line that touch become one: a pdf quad is per line,
/// and two of them meeting leaves a seam in the paint.
export function joined(boxes: ClientBox[]): ClientBox[] {
  const out: ClientBox[] = [];
  boxes
    .slice()
    .sort((a, b) => a.top - b.top || a.left - b.left)
    .forEach((b) => {
      const line = {
        left: b.left,
        top: b.top,
        right: b.right,
        bottom: b.bottom,
      };
      for (let i = out.length - 1; i >= 0; --i) {
        if (touch(line, out[i])) {
          const met = out.splice(i, 1)[0];
          line.left = Math.min(line.left, met.left);
          line.right = Math.max(line.right, met.right);
          line.top = Math.min(line.top, met.top);
          line.bottom = Math.max(line.bottom, met.bottom);
          // it may reach one passed over
          i = out.length;
        }
      }
      out.push(line);
    });
  return out;
}
