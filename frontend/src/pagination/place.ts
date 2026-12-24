// Points of the source on the pages, and the scroll position held over a
// layout.

import type { ViewportRect } from "../../page-api";
import { type Boundary, type SourcePoint } from "../odr.ts";
import { type Item } from "./pagination.ts";
import { Part } from "../lifecycle.ts";
import type { Pagination } from "./pagination.ts";

interface ReadingPosition {
  (): void;
  point: SourcePoint | null;
}

export class Place extends Part<Pagination> {
  viewportRect(node: Element | Range): ViewportRect {
    return this.api.getViewportRect
      ? this.api.getViewportRect(node)!
      : node.getBoundingClientRect();
  }

  /// Restores the scroll position after layout. With @p anchored, it follows
  /// the text at the top of the viewport; otherwise it keeps the offset.
  readingPosition(anchored: boolean): ReadingPosition {
    const port = this.context.port;
    const scrollLeft = port.scrollX;
    const scrollTop = port.scrollY;
    let point: SourcePoint | null = null;
    if (anchored) {
      const x = port.left + port.width / 2;
      const y = port.top + Math.min(80, port.height / 4);
      const caret = document.caretPositionFromPoint
        ? document.caretPositionFromPoint(x, y)
        : null;
      const r =
        !caret && document.caretRangeFromPoint
          ? document.caretRangeFromPoint(x, y)
          : null;
      const node = caret ? caret.offsetNode : r?.startContainer;
      const offset = caret ? caret.offset : r?.startOffset;
      point = node ? this.owner.view.sourcePoint(node, offset!) : null;
    }
    const top = (): number | null => {
      const at = point && this.projectedPoint(point);
      if (!at || this.owner.pending.contains(at[0])) {
        return null;
      }
      const probe = document.createRange();
      probe.setStart(at[0], at[1]);
      probe.collapse(true);
      const rect = this.viewportRect(probe);
      return rect.height ? rect.top : null;
    };
    const before = top();
    function restore() {
      const after = top();
      const targetTop =
        before !== null && after !== null
          ? port.scrollY + after - before
          : scrollTop;
      if (
        Math.abs(port.scrollY - targetTop) > 1 ||
        port.scrollX !== scrollLeft
      ) {
        port.scrollTo({
          left: scrollLeft,
          top: targetTop,
          behavior: "instant",
        });
      }
    }
    restore.point = point;
    return restore;
  }

  blockOf(point: SourcePoint): Item | null | undefined {
    let block: Element | null | undefined = point.element;
    while (block && !this.owner.source.sources.has(block)) {
      block = block.parentElement;
    }
    return block && this.owner.source.sources.get(block);
  }

  readonly projectedPoint = (point: SourcePoint): Boundary | null => {
    if (!point.element || !this.owner.original.contains(point.element)) {
      return null;
    }
    const item = this.blockOf(point);
    if (!item) {
      return null;
    }
    const positions = item.views.concat(item.tail ? [item.tail] : []);
    let fallback: Boundary | null = null;
    for (const shown of positions) {
      if (!shown.isConnected) {
        continue;
      }
      const candidates = [shown].concat(
        Array.from(shown.querySelectorAll<HTMLElement>("[data-odr-source-id]")),
      );
      for (const candidate of candidates) {
        const record = this.owner.view.mapping(candidate);
        if (
          record?.source !== point.element ||
          point.offset < record.start ||
          point.offset > record.end
        ) {
          continue;
        }
        const result = this.owner.view.boundary(
          this.owner.view.textMap(candidate),
          point.offset - record.start,
        );
        if (
          (point.offset === record.end && point.affinity !== "upstream") ||
          (point.offset === record.start && point.affinity === "upstream")
        ) {
          fallback = result;
        } else {
          return result;
        }
      }
    }
    return fallback;
  };
}
