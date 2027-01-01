// The pages shown beside those the view was rendered with: a page again, and
// those of other pdfs.

import type { OtherPdf } from "../../../page-api";
import { frameOf } from "../page-boxes.ts";
import type { OtherPage, Size } from "../types.ts";
import { Part } from "../../lifecycle.ts";
import type { Annotations } from "../annotations.ts";

/// What a page has as the one of its index, which its copy is not.
const OF_THE_PAGE = [
  "id",
  "data-odr-page",
  "data-odr-space",
  "data-odr-chunk",
  "data-odr-chunk-src",
  "data-odr-chunk-text",
  "data-odr-chunk-loading",
];

/// Another pdf, as its fragment has it.
interface Other {
  styles: HTMLElement[];
  /// The class its rules hang on.
  scope: string;
  pages: Record<number, HTMLElement>;
}

interface Copy {
  element: HTMLElement;
  page: HTMLElement;
  /// False until the page has loaded.
  filled: boolean;
}

/// Ends the ids in @p root, and what refers to them, with @p suffix.
function renameIds(root: Element, suffix: string) {
  const ids = new Set<string>();
  root.querySelectorAll("[id]").forEach((element) => {
    ids.add(element.id);
    element.id += suffix;
  });
  root.querySelectorAll("*").forEach((element) => {
    Array.from(element.attributes).forEach((attribute) => {
      if (attribute.value.includes("#")) {
        attribute.value = attribute.value.replace(/#([\w-]+)/g, (all, id) =>
          ids.has(id) ? all + suffix : all,
        );
      }
    });
  });
}

export class AddedPages extends Part<Annotations> {
  // by what is shown, and then in the order it is shown again
  private copies: Record<number, Copy[]> = {};
  private others = new Map<string, Other>();
  private placed: Record<string, HTMLElement[]> = {};
  private count = 0;

  private suffix(): string {
    return `-again${this.context.id}-${++this.count}`;
  }

  /// All that were ever shown.
  elements(): HTMLElement[] {
    // no `flatMap`, which Chrome has from 69 on
    const all: HTMLElement[] = [];
    Object.keys(this.copies).forEach((page) => {
      all.push(...this.copies[+page].map((copy) => copy.element));
    });
    Object.keys(this.placed).forEach((key) => all.push(...this.placed[key]));
    return all;
  }

  /// Drops them, once none is shown.
  forget() {
    this.others.forEach((other) => {
      other.styles.forEach((style) => style.remove());
    });
    this.copies = {};
    this.others.clear();
    this.placed = {};
  }

  /// The @p nth copy of @p page, whose index is @p index.
  copyOf(page: HTMLElement, index: number, nth: number): HTMLElement {
    this.copies[index] ??= [];
    const copies = this.copies[index];
    if (!copies[nth]) {
      const element = page.cloneNode(false) as HTMLElement;
      OF_THE_PAGE.forEach((name) => element.removeAttribute(name));
      element.classList.remove(
        "odr-chunk",
        "odr-chunk-near",
        "odr-page-current",
        "an-draw",
      );
      element.setAttribute("data-odr-copy", "");
      this.owner.pageLayout.unturn(element, page);
      copies[nth] = { element, page, filled: false };
      if (page.hasAttribute("data-odr-chunk-src")) {
        this.parts.chunks?.load(page).catch(() => {});
      }
    }
    this.fill(copies[nth]);
    return copies[nth].element;
  }

  private fill(copy: Copy) {
    if (copy.filled || copy.page.hasAttribute("data-odr-chunk-src")) {
      return;
    }
    copy.filled = true;
    const whole = copy.page.cloneNode(true) as HTMLElement;
    this.owner.pageLayout.unturn(whole, copy.page);
    whole
      .querySelectorAll("svg.an, .an-handles")
      .forEach((element) => element.remove());
    whole.querySelectorAll("mark").forEach((mark) => {
      mark.replaceWith(...Array.from(mark.childNodes));
    });
    renameIds(whole, this.suffix());
    copy.element.append(...Array.from(whole.childNodes));
    this.owner.fitRuns.fit(copy.element);
  }

  /// Shows the marks of a page on its copies.
  readonly mirror = () => {
    Object.keys(this.copies).forEach((index) => {
      this.copies[+index].forEach((copy) => {
        const element = copy.element;
        const page = copy.page;
        const frame = frameOf(element);
        if (!element.isConnected || frame === element) {
          return;
        }
        frame
          .querySelectorAll(":scope > svg.an")
          .forEach((svg) => svg.remove());
        frameOf(page)
          .querySelectorAll(":scope > svg.an")
          .forEach((svg) => {
            const copied = svg.cloneNode(true) as Element;
            copied
              .querySelectorAll("[data-odr-annotation]")
              .forEach((path) => path.removeAttribute("data-odr-annotation"));
            frame.appendChild(copied);
          });
        const saved = page.querySelectorAll<HTMLElement>("[data-odr-saved]");
        element
          .querySelectorAll<HTMLElement>("[data-odr-saved]")
          .forEach((mark, i) => {
            mark.style.display = saved[i]?.style.display ?? "";
          });
      });
    });
  };

  /// Reads the fragment of @p other, unless it is there from an earlier call.
  /// Answers the pages asked for.
  take(other: OtherPdf): OtherPage[] {
    const source = other.source;
    if (typeof source !== "string" || source === "") {
      throw new Error("odr.annotation: a source is called by a name");
    }
    const known = this.others.get(source) ?? this.read(other.html);
    this.others.set(source, known);
    const has = known.pages;
    const picked = other.pages ?? Object.keys(has).map(Number);
    return picked.map((page) => {
      if (!has[page]) {
        throw new RangeError(`odr.annotation: no page ${page} in ${source}`);
      }
      return { source, page };
    });
  }

  private read(html: string | undefined): Other {
    const template = document.createElement("template");
    template.innerHTML = html ?? "";
    const root = template.content.querySelector(".odr-document");
    const scope = Array.from(root?.classList ?? []).find((name) =>
      name.startsWith("odr-document-"),
    );
    if (!root || !scope) {
      throw new Error("odr.annotation: no fragment with a name suffix");
    }
    if (root.querySelector("[data-odr-chunk-src]")) {
      throw new Error("odr.annotation: a fragment that loads its pages later");
    }
    const pages: Record<number, HTMLElement> = {};
    root.querySelectorAll<HTMLElement>("[data-odr-page]").forEach((page) => {
      pages[+page.getAttribute("data-odr-page")!] = page;
    });
    const styles = Array.from(
      template.content.querySelectorAll("style"),
      (style) => document.head.appendChild(document.importNode(style, true)),
    );
    return { styles, scope, pages };
  }

  /// The @p nth showing of a page that `take` answered.
  placeOf(slot: OtherPage, nth: number): HTMLElement {
    const key = `${slot.source}:${slot.page}`;
    this.placed[key] ??= [];
    this.placed[key][nth] ??= this.place(
      this.others.get(slot.source)!,
      slot.page,
    );
    return this.placed[key][nth];
  }

  private place(other: Other, page: number): HTMLElement {
    const given = document.importNode(other.pages[page], true);
    const size = this.measure(other, given);
    const content = document.createElement("div");
    content.className = other.scope;
    content.style.cssText =
      "position:absolute;top:0;right:0;bottom:0;left:0;" +
      "margin:0;min-width:0;background:none;zoom:1";
    content.append(...Array.from(frameOf(given).childNodes));
    // to a page of a document that is not here
    content.querySelectorAll('a[href^="#"]').forEach((link) => link.remove());
    renameIds(content, this.suffix());

    const element = document.createElement("div");
    element.className = "p odr-page";
    element.setAttribute("data-odr-copy", "");
    const frame = document.createElement("div");
    frame.className = "pc";
    frame.appendChild(content);
    element.appendChild(frame);
    this.owner.pageLayout.shape(element, size[0], size[1]);
    element.style.setProperty("--odr-pdf-height", `${size[1]}px`);
    element.style.setProperty(
      "--odr-pdf-print-scale",
      String(Math.floor(size[1]) / size[1]),
    );
    this.owner.fitRuns.fit(element);
    return element;
  }

  /// The size its rules give @p page, in css pixels.
  private measure(other: Other, page: HTMLElement): Size {
    const box = page.cloneNode(false) as HTMLElement;
    box.removeAttribute("id");
    box.classList.remove("odr-page");
    const probe = document.createElement("div");
    probe.className = other.scope;
    probe.style.cssText =
      "position:absolute;width:0;height:0;overflow:hidden;visibility:hidden";
    probe.appendChild(box);
    this.context.root.appendChild(probe);
    const style = getComputedStyle(box);
    const size: Size = [parseFloat(style.width), parseFloat(style.height)];
    probe.remove();
    return size;
  }
}
