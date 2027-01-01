// Questions to the DOM and its events that every script asks.

import type { Boundary } from "./odr.ts";

/// @p node, or the element around a text; null for neither.
export function elementOf(node: Node | null | undefined): Element | null {
  return node?.nodeType === 1
    ? (node as Element)
    : (node?.parentElement ?? null);
}

/// Whether a key at @p target is for a form field. The one that waits on a
/// selected cell leaves its keys to the sheet.
export function isFormField(target: EventTarget | null) {
  return (
    target !== null &&
    /^(INPUT|TEXTAREA|SELECT)$/.test((target as Element).tagName) &&
    !(target as Element).classList.contains("odr-sheet-waiting")
  );
}

/// Whether a key at @p target types into a field the page or the host owns.
export function typingIn(target: EventTarget | null) {
  return (
    isFormField(target) || !!(target as HTMLElement | null)?.isContentEditable
  );
}

/// Whether an input method takes the key. WebKit tells by the code alone, as
/// Chrome does of the key that starts a composition.
export function isComposingKey(event: KeyboardEvent) {
  return event.isComposing || event.keyCode === 229;
}

/// Whether the page is used by touch first. An android WebView can deny it.
export function coarsePointer() {
  return (
    typeof window.matchMedia === "function" &&
    window.matchMedia("(pointer: coarse)").matches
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
