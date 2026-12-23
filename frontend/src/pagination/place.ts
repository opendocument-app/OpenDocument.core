// Points of the source on the pages, and the scroll position held over a
// layout.

import type { ViewportRect } from "../../page-api";
import { type Boundary, type SourcePoint, odr } from "../odr.ts";
import { sources } from "./source.ts";
import { type Item, original, pending, view } from "./state.ts";

interface ReadingPosition {
  (): void;
  point: SourcePoint | null;
}

export function viewportRect(node: Element | Range): ViewportRect {
  return odr.getViewportRect
    ? odr.getViewportRect(node)!
    : node.getBoundingClientRect();
}

/// Restores the scroll position after layout. With @p anchored, it follows
/// the text at the top of the viewport; otherwise it keeps the offset.
export function readingPosition(anchored: boolean): ReadingPosition {
  const scrollLeft = window.scrollX,
    scrollTop = window.scrollY;
  let point: SourcePoint | null = null;
  if (anchored) {
    const x = window.innerWidth / 2,
      y = Math.min(80, window.innerHeight / 4);
    const caret = document.caretPositionFromPoint
      ? document.caretPositionFromPoint(x, y)
      : null;
    const r =
      !caret && document.caretRangeFromPoint
        ? document.caretRangeFromPoint(x, y)
        : null;
    const node = caret ? caret.offsetNode : r && r.startContainer;
    const offset = caret ? caret.offset : r && r.startOffset;
    point = node && view.sourcePoint(node, offset!);
  }
  function top(): number | null {
    const at = point && projectedPoint(point);
    if (!at || pending.contains(at[0])) return null;
    const probe = document.createRange();
    probe.setStart(at[0], at[1]);
    probe.collapse(true);
    const rect = viewportRect(probe);
    return rect.height ? rect.top : null;
  }
  const before = top();
  function restore() {
    const after = top();
    const targetTop =
      before !== null && after !== null
        ? window.scrollY + after - before
        : scrollTop;
    if (
      Math.abs(window.scrollY - targetTop) > 1 ||
      window.scrollX !== scrollLeft
    )
      window.scrollTo({
        left: scrollLeft,
        top: targetTop,
        behavior: "instant",
      });
  }
  restore.point = point;
  return restore;
}

export function blockOf(point: SourcePoint): Item | null | undefined {
  let block: Element | null | undefined = point.element;
  while (block && !sources.has(block)) block = block.parentElement;
  return block && sources.get(block);
}

export function projectedPoint(point: SourcePoint): Boundary | null {
  if (!point.element || !original.contains(point.element)) return null;
  const item = blockOf(point);
  if (!item) return null;
  let positions = item.views.concat(item.tail ? [item.tail] : []),
    fallback: Boundary | null = null;
  for (let i = 0; i < positions.length; ++i) {
    const shown = positions[i];
    if (!shown.isConnected) continue;
    const candidates = [shown].concat(
      Array.from(shown.querySelectorAll<HTMLElement>("[data-odr-source-id]")),
    );
    for (let j = 0; j < candidates.length; ++j) {
      const record = view.mapping(candidates[j]);
      if (
        !record ||
        record.source !== point.element ||
        point.offset < record.start ||
        point.offset > record.end
      )
        continue;
      const result = view.boundary(
        view.textMap(candidates[j]),
        point.offset - record.start,
      );
      if (
        (point.offset === record.end && point.affinity !== "upstream") ||
        (point.offset === record.start && point.affinity === "upstream")
      )
        fallback = result;
      else return result;
    }
  }
  return fallback;
}
