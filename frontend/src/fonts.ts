// The fonts a view names and cannot draw, and fonts a host adds late; see
// `docs/design/font-sources.md`.

import { odr } from "./odr.ts";

const generic =
  /^(serif|sans-serif|monospace|cursive|fantasy|system-ui|math|emoji|fangsong)$/i;

// The first family of each `font-family` the view states, inline or in a
// rule, as core writes it. A `var()` is the viewer's own font, not the
// document's.
function families(): string[] {
  const seen: Record<string, boolean> = Object.create(null);
  const result: string[] = [];
  function take(value: string) {
    if (/var\(/.test(value || "")) return;
    const first = odr.firstFontFamily!(value);
    if (first && !generic.test(first) && !seen[first.toLowerCase()]) {
      seen[first.toLowerCase()] = true;
      result.push(first);
    }
  }
  const styled = document.querySelectorAll<HTMLElement>(
    '[style*="font-family"]',
  );
  for (let i = 0; i < styled.length; ++i) take(styled[i].style.fontFamily);
  for (let s = 0; s < document.styleSheets.length; ++s) {
    let rules: CSSRuleList;
    try {
      rules = document.styleSheets[s].cssRules;
    } catch (e) {
      continue; // another origin's sheet
    }
    for (let r = 0; r < rules.length; ++r) {
      const rule = rules[r] as CSSStyleRule;
      if (rule.style && !((rule as CSSRule) instanceof CSSFontFaceRule))
        take(rule.style.fontFamily);
    }
  }
  return result;
}

let context: CanvasRenderingContext2D;
// Whether text in @p family measures unlike text in each fallback, so a
// font of that name draws it.
function draws(family: string): boolean {
  context = context || document.createElement("canvas").getContext("2d")!;
  const sample = "mmmmmmmmmmlli0Oo@WgQ";
  const name = `"${family.replace(/["\\]/g, "\\$&")}"`;
  return ["monospace", "serif", "sans-serif"].some((fallback) => {
    context.font = `72px ${fallback}`;
    const plain = context.measureText(sample).width;
    context.font = `72px ${name},${fallback}`;
    return context.measureText(sample).width !== plain;
  });
}

function start() {
  // The first family in a CSSOM spelling, including quoted commas and escapes.
  odr.firstFontFamily = function (value) {
    const match =
      /^\s*(?:"((?:[^"\\]|\\.)*)"|'((?:[^'\\]|\\.)*)'|([^,]*))/.exec(
        value || "",
      )!;
    const first =
      match[1] !== undefined
        ? match[1]
        : match[2] !== undefined
          ? match[2]
          : match[3].trim();
    return first.replace(
      /\\([0-9a-f]{1,6})[ \t\r\n\f]?|\\(.)/gi,
      (_, hex, escaped) => {
        if (hex === undefined) return escaped;
        const code = parseInt(hex, 16);
        return String.fromCodePoint(
          code === 0 || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)
            ? 0xfffd
            : code,
        );
      },
    );
  };
  if (!window.FontFace || !document.fonts) return;

  odr.fonts = {
    // The families the view names that no font draws, after the faces the
    // sources offer for them have loaded or failed.
    missing() {
      const names = families();
      return Promise.all(
        names.map((family) => {
          const name = `16px "${family.replace(/["\\]/g, "\\$&")}"`;
          return document.fonts.load(name).catch(() => {});
        }),
      ).then(() => names.filter((family) => !draws(family)));
    },
    // Loads @p source, a url or the bytes of a font, as a face of @p family,
    // and draws the text in it. A text document lays out its pages again.
    add(family, source, descriptors) {
      const face = new FontFace(
        family,
        typeof source === "string" && !/^url\(/.test(source)
          ? `url("${source.replace(/["\\]/g, "\\$&")}")`
          : source,
        descriptors || {},
      );
      // loading in the set, it tells the pagination when it is done
      document.fonts.add(face);
      return face.load().then(
        () => true,
        () => {
          document.fonts.delete(face);
          return false;
        },
      );
    },
  };
}

start();
