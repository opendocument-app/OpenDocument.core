// Questions to the DOM and its events that every script asks.

import type { Boundary } from "./odr.ts";

/// @p node, or the element around a text; null for neither.
export function elementOf(node: Node | null | undefined): Element | null {
  return node?.nodeType === 1
    ? (node as Element)
    : (node?.parentElement ?? null);
}

/// Whether a key at @p target types into a field the page or the host owns.
export function typingIn(target: EventTarget | null) {
  return (
    target !== null &&
    ((target as HTMLElement).isContentEditable ||
      /^(INPUT|TEXTAREA|SELECT)$/.test((target as HTMLElement).tagName))
  );
}

/// The point of the text under a point of the window, null for none.
export function caretAt(x: number, y: number): Boundary | null {
  if (document.caretPositionFromPoint) {
    const caret = document.caretPositionFromPoint(x, y);
    return caret && [caret.offsetNode, caret.offset];
  }
  const range = document.caretRangeFromPoint?.(x, y);
  return range ? [range.startContainer, range.startOffset] : null;
}

/// The points @p event covers; a synthetic one coalesces none and is its own.
export function samplesOf(event: PointerEvent): PointerEvent[] {
  const samples = event.getCoalescedEvents?.() ?? [];
  return samples.length === 0 ? [event] : samples;
}

/// Sets attribute @p name, or takes it off for null.
export function setOrRemove(
  element: Element,
  name: string,
  value: string | null,
) {
  if (value === null) {
    element.removeAttribute(name);
  } else {
    element.setAttribute(name, value);
  }
}
