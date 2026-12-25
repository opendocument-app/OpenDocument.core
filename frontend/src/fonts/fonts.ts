// The fonts a view names and cannot draw, and fonts a host adds late; see
// `docs/design/font-sources.md`.

import { firstFamily } from "./font-family.ts";
import { Installed } from "../lifecycle.ts";

const generic =
  /^(serif|sans-serif|monospace|cursive|fantasy|system-ui|math|emoji|fangsong)$/i;

export class Fonts extends Installed {
  private canvas!: CanvasRenderingContext2D;

  // The first family of each `font-family` the view states, inline or in a
  // rule, as core writes it. A `var()` is the viewer's own font, not the
  // document's.
  private families(): string[] {
    const seen: Record<string, boolean> = Object.create(null);
    const result: string[] = [];
    function take(value: string) {
      if ((value || "").includes("var(")) {
        return;
      }
      const first = firstFamily(value);
      if (first && !generic.test(first) && !seen[first.toLowerCase()]) {
        seen[first.toLowerCase()] = true;
        result.push(first);
      }
    }
    take(this.context.root.style.fontFamily);
    this.context
      .findAll('[style*="font-family"]')
      .forEach((element) => take(element.style.fontFamily));
    const styles = this.context.styles<HTMLStyleElement | HTMLLinkElement>(
      "style,link",
    );
    for (const element of styles) {
      let rules: CSSRuleList;
      try {
        rules = element.sheet!.cssRules;
      } catch {
        continue; // another origin's sheet, or none
      }
      for (const rule of rules) {
        const style = (rule as CSSStyleRule).style;
        if (style && !(rule instanceof CSSFontFaceRule)) {
          take(style.fontFamily);
        }
      }
    }
    return result;
  }

  // Whether text in @p family measures unlike text in each fallback, so a
  // font of that name draws it.
  private draws(family: string): boolean {
    this.canvas ||= document.createElement("canvas").getContext("2d")!;
    const sample = "mmmmmmmmmmlli0Oo@WgQ";
    const name = `"${family.replace(/["\\]/g, "\\$&")}"`;
    return ["monospace", "serif", "sans-serif"].some((fallback) => {
      this.canvas.font = `72px ${fallback}`;
      const plain = this.canvas.measureText(sample).width;
      this.canvas.font = `72px ${name},${fallback}`;
      return this.canvas.measureText(sample).width !== plain;
    });
  }

  start() {
    if (!window.FontFace || !document.fonts) {
      return;
    }

    this.api.fonts = {
      // The families the view names that no font draws, after the faces the
      // sources offer for them have loaded or failed.
      missing: () => {
        const names = this.families();
        return Promise.all(
          names.map((family) => {
            const name = `16px "${family.replace(/["\\]/g, "\\$&")}"`;
            return document.fonts.load(name).catch(() => {});
          }),
        ).then(() => names.filter((family) => !this.draws(family)));
      },
      // Loads @p source, a url or the bytes of a font, as a face of @p family,
      // and draws the text in it. A text document lays out its pages again.
      add: (family, source, descriptors) => {
        const face = new FontFace(
          family,
          typeof source === "string" && !source.startsWith("url(")
            ? `url("${source.replace(/["\\]/g, "\\$&")}")`
            : source,
          descriptors ?? {},
        );
        // loading in the set, it tells the pagination when it is done
        document.fonts.add(face);
        const remove = this.context.own(() => document.fonts.delete(face));
        return face.load().then(
          () => true,
          () => {
            remove();
            return false;
          },
        );
      },
    };
  }
}
