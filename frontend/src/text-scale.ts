// The text of a text document larger or smaller, its lines wrapped anew; see
// `docs/design/pagination.md`.

import { Installed } from "./lifecycle.ts";
import { define } from "./odr.ts";

const PROPERTY = "--odr-text-scale";
const minScale = 0.5;
const maxScale = 4;

function clamp(value: number): number {
  return Math.min(maxScale, Math.max(minScale, value));
}

const absolute = /^-?[\d.]+(?:pt|px|pc|in|cm|mm|q)$/i;

// Core writes the sizes of the text inline, in pt. Text fitted to a shape
// keeps its size.
function restyle(element: HTMLElement | SVGElement) {
  if (element instanceof SVGElement) {
    return;
  }
  ["font-size", "line-height"].forEach((property) => {
    const value = element.style.getPropertyValue(property);
    if (absolute.test(value)) {
      element.style.setProperty(
        property,
        `calc(${value} * var(--odr-text-scale, 1))`,
        element.style.getPropertyPriority(property),
      );
    }
  });
}

function restyleAll(node: HTMLElement | DocumentFragment) {
  if (node.nodeType === 1 && (node as HTMLElement).hasAttribute("style")) {
    restyle(node as HTMLElement);
  }
  node.querySelectorAll<HTMLElement>("[style]").forEach(restyle);
  node.querySelectorAll("template").forEach((template) => {
    restyleAll(template.content);
  });
}

export class TextScale extends Installed {
  private root!: HTMLElement;
  private source!: HTMLElement;
  private scale = 1;
  private observer: MutationObserver | null = null;

  // From the first scale other than 1 on, so a view never scaled is left as
  // core wrote it; what an edit, an undo or a participant puts in follows.
  // The pages are clones of the source and the templates.
  private watch() {
    if (this.observer !== null) {
      return;
    }
    const style = this.root.style;
    const stated = style.getPropertyValue(PROPERTY);
    restyleAll(this.root);
    this.observer = new MutationObserver((records) => {
      records.forEach((record) => {
        if (record.type === "attributes") {
          restyle(record.target as HTMLElement);
        } else {
          record.addedNodes.forEach((node) => {
            if (node.nodeType === 1) {
              restyleAll(node as HTMLElement);
            }
          });
        }
      });
    });
    this.observer.observe(this.source, {
      subtree: true,
      childList: true,
      attributes: true,
      attributeFilter: ["style"],
    });
    this.context.own(() => {
      this.observer!.disconnect();
      style.setProperty(PROPERTY, stated);
    });
  }

  // Keeps the text at the top of the viewport there, in a flow.
  private keepPlace(): () => void {
    const port = this.context.port;
    const x = port.left + port.width / 2;
    const y = port.top + Math.min(80, port.height / 4);
    let range: Range | null = null;
    if (document.caretPositionFromPoint) {
      const caret = document.caretPositionFromPoint(x, y);
      if (caret) {
        range = document.createRange();
        range.setStart(caret.offsetNode, caret.offset);
      }
    } else if (document.caretRangeFromPoint) {
      range = document.caretRangeFromPoint(x, y);
    }
    const before = range && this.api.getViewportRect(range)!.top;
    return () => {
      if (!range?.startContainer.isConnected) {
        return;
      }
      port.scrollBy(0, this.api.getViewportRect(range)!.top - before!);
    };
  }

  start() {
    this.root = this.context.find<HTMLElement>("[data-odr-pagination]")!;
    this.source = this.root?.querySelector<HTMLElement>(
      ".odr-pagination-original",
    )!;
    if (!this.source) {
      return;
    }
    // `HtmlConfig::text_scale`, before the first layout
    const opening = parseFloat(this.root.style.getPropertyValue(PROPERTY));
    if (isFinite(opening) && opening !== 1) {
      this.watch();
      this.scale = clamp(opening);
      this.root.style.setProperty(PROPERTY, String(this.scale));
    }

    this.api.getTextScale = () => this.scale;

    // 1 is the size the document states.
    this.api.setTextScale = (value) => {
      const next = clamp(Number(value));
      if (value === null || !isFinite(next) || next === this.scale) {
        return this.scale;
      }
      this.watch();
      this.scale = next;
      const apply = () => {
        this.root.style.setProperty(PROPERTY, String(next));
      };
      const pagination = this.api.pagination;
      if (pagination?.getState().active) {
        pagination.restyle(apply);
      } else {
        const restore = this.keepPlace();
        apply();
        restore();
      }
      this.context.emit("onTextScaleChange", this.scale);
      return this.scale;
    };
  }
}

define({
  name: "text-scale",
  install(context) {
    new TextScale(context).start();
  },
});
