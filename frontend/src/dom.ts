// Questions to the DOM and its events that every script asks.

import type { Odr, ViewportRect } from "../page-api";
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

function matchesMedia(query: string) {
  return (
    typeof window.matchMedia === "function" && window.matchMedia(query).matches
  );
}

/// Whether the page is used by touch first. An android WebView can deny it.
export function coarsePointer() {
  return matchesMedia("(pointer: coarse)");
}

/// Whether the reader asked for less motion.
export function reducedMotion() {
  return matchesMedia("(prefers-reduced-motion: reduce)");
}

/// Whether the browser paints ranges by name, without elements for them.
export function paintsHighlights() {
  return (
    typeof CSS !== "undefined" &&
    CSS.highlights !== undefined &&
    typeof Highlight === "function"
  );
}

/// The box of @p target in viewport coordinates. Whether its own rect has the
/// zoom of the body depends on the browser, which `viewport.js` evens out.
export function viewportRect(
  api: Partial<Pick<Odr, "getViewportRect">>,
  target: Element | Range,
): ViewportRect {
  return api.getViewportRect?.(target) ?? target.getBoundingClientRect();
}

/// The range @p event states it changes, undefined where it states none or
/// the browser cannot tell.
export function statedRange(
  event: Partial<Pick<InputEvent, "getTargetRanges">>,
) {
  const ranges = event.getTargetRanges?.() ?? [];
  return ranges.length === 1 ? ranges[0] : undefined;
}

/// Whether the browser writes what the `beforeinput` @p event announces.
/// WebKit may let a composition be cancelled, but it is not an edit we own.
export function browserWrites(event: InputEvent) {
  return !event.cancelable || event.inputType.includes("Composition");
}

/// The lines that @p style draws, by name. Older browsers state them in the
/// shorthand alone.
export function decorationLines(style: CSSStyleDeclaration) {
  return style.textDecorationLine || style.textDecoration || "";
}

/// Whether the computed @p style shows bold, which some browsers give as a
/// word and others as a number.
export function isBold(style: CSSStyleDeclaration) {
  return style.fontWeight === "bold" || Number(style.fontWeight) >= 600;
}

/// Whether the computed @p style shows italic. An oblique may have an angle.
export function isItalic(style: CSSStyleDeclaration) {
  return /^(italic|oblique)/.test(style.fontStyle);
}

/// Takes the `style` attribute of @p element off where nothing is left in it.
/// It is read first: Chrome else writes an empty one later.
export function dropEmptyStyle(element: Element) {
  if (element.getAttribute("style") === "") {
    element.removeAttribute("style");
  }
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

/// How many places @p node has past its first.
function lengthOf(node: Node) {
  return node.nodeType === 1
    ? node.childNodes.length
    : (node as CharacterData).length;
}

/// The selection of the window. WebKit may state a place past the end of a node
/// an edit took children from; it is put to the end.
export function windowSelection(): Selection | null {
  const selection = window.getSelection();
  const anchor = selection?.anchorNode;
  const focus = selection?.focusNode;
  if (selection && anchor && focus) {
    const anchorEnd = lengthOf(anchor);
    const focusEnd = lengthOf(focus);
    if (
      selection.anchorOffset > anchorEnd ||
      selection.focusOffset > focusEnd
    ) {
      selection.setBaseAndExtent(
        anchor,
        Math.min(selection.anchorOffset, anchorEnd),
        focus,
        Math.min(selection.focusOffset, focusEnd),
      );
    }
  }
  return selection;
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
