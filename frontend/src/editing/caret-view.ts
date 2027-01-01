// Keeps the caret on the screen.

import { elementOf } from "../dom.ts";
import type { Context } from "../lifecycle.ts";

/// How far @p from to @p to lies outside @p start to @p end, signed.
function past(from: number, to: number, start: number, end: number) {
  return from < start ? from - start : Math.max(0, to - end);
}

/// Scrolls as far as the caret needs: the browser does so only for text it
/// writes itself. A selection may end far from what the reader looks at.
export function revealCaret(context: Context) {
  const selection = window.getSelection()!;
  if (!selection.isCollapsed || selection.rangeCount === 0) {
    return;
  }
  const caret = document.createRange();
  caret.setStart(selection.focusNode!, selection.focusOffset);
  const node = caret.startContainer;
  // an empty line has no rect of its own
  const measured = caret.getClientRects().length > 0 ? caret : elementOf(node)!;
  const rect = context.scriptApi.getViewportRect
    ? context.scriptApi.getViewportRect(measured)!
    : measured.getBoundingClientRect();
  const port = context.port;
  const shown = port.shown;
  const x = past(rect.left, rect.right, shown.left, shown.right);
  const y = past(rect.top, rect.bottom, shown.top, shown.bottom);
  if (x !== 0 || y !== 0) {
    (port.scroller ?? window).scrollBy({
      left: x,
      top: y,
      behavior: "instant",
    });
  }
}
