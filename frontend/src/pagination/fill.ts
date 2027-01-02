// Adds a page and fills it, splitting a paragraph at a rendered line.

import type { TextMap } from "../odr.ts";
import { type Item, type PageBox } from "./pagination.ts";
import { Part } from "../lifecycle.ts";
import type { Pagination } from "./pagination.ts";

export class Fill extends Part<Pagination> {
  private get flow() {
    return this.owner.flow;
  }

  /// The page being filled.
  private get current() {
    return this.flow.current!;
  }

  page(key: string): PageBox {
    const template = this.owner.templates[key] || this.owner.templates.root;
    const node = template.content.firstElementChild!.cloneNode(
      true,
    ) as HTMLElement;
    if (this.flow.opening || this.flow.replacingPages > 0) {
      node.style.animation = "none";
      if (this.flow.replacingPages > 0) {
        --this.flow.replacingPages;
      }
    }
    node.querySelectorAll("[data-odr-marginal]").forEach((placeholder) => {
      const marginal = this.owner.root.querySelector<HTMLTemplateElement>(
        `template[data-odr-marginal-template="${placeholder.getAttribute(
          "data-odr-marginal",
        )}"]`,
      );
      if (marginal) {
        placeholder.replaceWith(marginal.content.cloneNode(true));
      }
    });
    node
      .querySelectorAll(".odr-pagination-header, .odr-pagination-footer")
      .forEach((margin) => {
        margin.setAttribute("contenteditable", "false");
      });
    node.querySelectorAll("[id]").forEach((n) => {
      n.removeAttribute("id");
    });
    this.owner.column.insertBefore(node, this.owner.pending);
    this.flow.current = {
      node,
      body: node.querySelector<HTMLElement>(".odr-pagination-body")!,
      layout: template.getAttribute("data-odr-page-template")!,
      next: template.getAttribute("data-odr-next-layout")!,
      master: template.getAttribute("data-odr-master-page")!,
      count: 0,
      oversized: false,
      checkpoint: {
        item: this.flow.queue[this.flow.index],
        offset: this.flow.queue[this.flow.index]
          ? this.flow.queue[this.flow.index].offset
          : 0,
        pendingBreak: this.flow.pendingBreak,
      },
    };
    this.flow.pages.push(this.flow.current);
    this.owner.pending.style.width = `${this.flow.current.body.offsetWidth}px`;
    return this.flow.current;
  }

  /// Whether the line of @p item before @p end, where a page ends, is one of a
  /// justified paragraph that goes on.
  private fillsLastLine(item: Item, end: number) {
    return (
      getComputedStyle(item.node).textAlign === "justify" &&
      this.owner.view
        .range(item.map, end - 1, end)
        .cloneContents()
        .querySelector("br") === null
    );
  }

  accept(item: Item, clone: HTMLElement, end: number) {
    item.views.push(clone);
    if (end < item.map.length && this.fillsLastLine(item, end)) {
      clone.style.textAlignLast = "justify";
    }
    if (end === item.map.length) {
      this.owner.tails.dropTail(item);
    } else if (item.tail) {
      this.owner.view
        .range(this.owner.view.textMap(item.tail), 0, end - item.offset)
        .deleteContents();
      this.owner.view.bind(item.tail, item.node, end, item.map.length);
      item.tail.style.marginTop = "0";
      item.tail.style.textIndent = "0";
    }
    item.offset = end;
    ++this.current.count;
    item.needsPage = end < item.map.length;
  }

  fits(): boolean {
    return this.current.body.scrollHeight <= this.current.body.clientHeight + 1;
  }

  /// The box of the text in @p map from @p start to @p end. A range that ends
  /// behind a break ends where the next line starts, and WebKit counts that
  /// line.
  private boxOf(map: TextMap, start: number, end: number) {
    const range = this.owner.view.range(map, start, end);
    const last = map.entries.find((entry) => entry.end === end)?.node;
    if (last?.nodeName === "BR") {
      range.setEndAfter(last);
    }
    return range.getBoundingClientRect();
  }

  /// The first offset in @p map whose glyph ends below @p limit.
  private firstAfter(map: TextMap, limit: number): number {
    let low = 0;
    let high = map.length;
    while (low < high) {
      const middle = (low + high) >> 1;
      // the box of more than a break leaves out the breaks, which have no width
      const bottom = Math.max(
        this.boxOf(map, 0, middle + 1).bottom,
        this.boxOf(map, middle, middle + 1).bottom,
      );
      if (bottom <= limit + 0.1) {
        low = middle + 1;
      } else {
        high = middle;
      }
    }
    return low;
  }

  paragraph(item: Item): boolean {
    if (!item.map.length) {
      return false;
    }
    const start = item.offset;
    let end = Math.min(item.map.length, start + 512);
    let shown: HTMLElement;
    while (true) {
      shown = this.owner.source.fragment(item, start, end);
      this.current.body.appendChild(shown);
      if (!this.fits() || end === item.map.length) {
        break;
      }
      shown.remove();
      end = Math.min(item.map.length, start + (end - start) * 2);
    }
    if (!this.fits()) {
      const map = this.owner.view.textMap(shown);
      let cut = this.firstAfter(
        map,
        this.current.body.getBoundingClientRect().bottom,
      );
      if (cut < map.length) {
        // Different fonts can have different glyph bottoms on the same line.
        const overflowing = this.boxOf(map, cut, cut + 1);
        cut = this.firstAfter(map, overflowing.top);
      }
      // A glyph can fit while its line box does not. Retain only whole lines.
      while (cut > 0) {
        const last = this.boxOf(map, cut - 1, cut);
        const candidate = this.owner.source.fragment(item, start, start + cut);
        shown.replaceWith(candidate);
        if (this.fits()) {
          shown = candidate;
          end = start + cut;
          break;
        }
        candidate.replaceWith(shown);
        const earlier = this.firstAfter(map, last.top);
        // Zero-height glyphs may offer no earlier line boundary.
        cut = earlier < cut ? earlier : 0;
      }
      if (cut === 0 || end === start) {
        shown.remove();
        if (this.current.count > 0) {
          item.needsPage = true;
          return true;
        }
        // Even one line, or the paragraph's fixed box, is taller than a page.
        return false;
      }
    }
    this.accept(item, shown, end);
    return true;
  }

  /// Where the text laid out so far ends, in the viewport.
  written(): number {
    const last = this.current.body.lastElementChild;
    return last
      ? this.owner.place.viewportRect(last).bottom
      : this.owner.place.viewportRect(this.current.body).top;
  }
}
