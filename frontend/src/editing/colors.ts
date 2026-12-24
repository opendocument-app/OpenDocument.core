// The colours of the document.

import { Part } from "../lifecycle.ts";
import type { EditingMode } from "./editing.ts";

export class Colors extends Part<EditingMode> {
  /// The css colour that shows @p node's text at automatic, as the next
  /// render will (`data-odr-automatic-color`).
  readonly automaticColor = (node: Element) => {
    const rule = this.context.root.getAttribute("data-odr-automatic-color");
    return rule === "none" || (rule === "link" && node.closest("a") !== null)
      ? "inherit"
      : "var(--odr-auto-color,initial)";
  };

  /// The text, highlight and fill colours the document states, as `#rrggbb`,
  /// also where the page shows others in dark mode.
  readonly documentColors = () => {
    const colors = new Set<string>();
    function read(style: CSSStyleDeclaration) {
      [style.color, style.backgroundColor, style.fill].forEach((value) => {
        const rgb = /^rgb\((\d+), (\d+), (\d+)\)$/.exec(value);
        if (rgb !== null) {
          colors.add(
            `#${rgb
              .slice(1)
              .map((part) => `0${Number(part).toString(16)}`.slice(-2))
              .join("")}`,
          );
        }
      });
    }
    this.context.root
      .querySelectorAll<HTMLElement>("[style]:not(.odr-sheet-editor)")
      .forEach((element) => {
        read(element.style);
      });
    // a sheet's cell styles, which `StyleRegistry` writes as
    // `.odr-document .c0.c0.c0`
    this.context.outer.querySelectorAll("style").forEach((element) => {
      // old WebViews give some elements no sheet
      if (element.sheet === null) {
        return;
      }
      Array.from(element.sheet.cssRules as Iterable<CSSRule>).forEach(
        (rule) => {
          if (
            /^\.odr-document (\.[\w-]+)\1\1$/.test(
              (rule as CSSStyleRule).selectorText || "",
            )
          ) {
            read((rule as CSSStyleRule).style);
          }
        },
      );
    });
    return Array.from(colors);
  };
}
