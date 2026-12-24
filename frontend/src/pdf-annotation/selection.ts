// Marks on the selected text.

import type {
  AnnotationColor,
  AnnotationStyle,
  AnnotationTool,
} from "../../page-api";
import { joined, overInk } from "./line-boxes.ts";
import { toBox } from "./page-boxes.ts";
import { known, rgbOf, takesPointer } from "./tools.ts";
import type { Box, ClientBox } from "./types.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

/// The selection-layer nodes a range touches. The gap spacers count: a word
/// break is inside what the reader marked, and leaving it out breaks one
/// mark into a bar per word.
const RUNS = ".sr,.sg,.sw";

function selectedRuns(selection: Selection, range: Range): Element[] {
  let scope = range.commonAncestorContainer as Element | null;
  if (!scope!.querySelectorAll) {
    scope = scope!.parentElement;
  }
  if (!scope) {
    return [];
  }
  const self = scope.closest ? scope.closest(RUNS) : null;
  if (self) {
    return [self];
  }
  return Array.from(scope.querySelectorAll(RUNS)).filter((run) =>
    selection.containsNode(run, true),
  );
}

/// One run's covered box; a partly selected run takes its horizontal edges
/// from the rects, clamped to the run, and its vertical ones from the ink.
function runBox(
  run: Element,
  rects: DOMRectList,
  selection: Selection,
  glyphs: ClientBox[],
): ClientBox | null {
  const box = run.getBoundingClientRect();
  let left = box.left;
  let right = box.right;
  if (!selection.containsNode(run, false)) {
    left = Infinity;
    right = -Infinity;
    for (let i = 0; i < rects.length; ++i) {
      const rect = rects[i];
      if (
        rect.width < 0.5 ||
        rect.bottom <= box.top ||
        rect.top >= box.bottom ||
        rect.right <= box.left ||
        rect.left >= box.right
      ) {
        continue;
      }
      left = Math.min(left, Math.max(rect.left, box.left));
      right = Math.max(right, Math.min(rect.right, box.right));
    }
  }
  if (right - left < 0.5) {
    return null;
  }
  const ink = overInk(box, glyphs);
  return { left, top: ink[0], right, bottom: ink[1] };
}

export class TextMarks extends Part<Annotations> {
  private pushBox(
    byPage: Record<string, Box[]>,
    left: number,
    top: number,
    right: number,
    bottom: number,
  ) {
    if (right - left < 0.5 || bottom - top < 0.5) {
      return;
    }
    const page = this.owner.pageBoxes.pageAt(
      (left + right) / 2,
      (top + bottom) / 2,
    );
    if (!page) {
      return;
    }
    const index = +page.getAttribute("data-odr-page")!;
    const a = toBox(page, left, top);
    const b = toBox(page, right, bottom);
    // a turned page swaps the corners
    (byPage[index] = byPage[index] || []).push([
      Math.min(a[0], b[0]),
      Math.min(a[1], b[1]),
      Math.max(a[0], b[0]),
      Math.max(a[1], b[1]),
    ]);
  }

  /// Every glyph-layer rect on the page, read once per mark. `runBox` walks
  /// this rather than the DOM, which would be a layout per run.
  private glyphRects(): DOMRect[] {
    const out: DOMRect[] = [];
    const glyphs = this.context.findAll(".g");
    for (let i = 0; i < glyphs.length; ++i) {
      if (glyphs[i].textContent.length === 0) {
        continue;
      }
      const r = glyphs[i].getBoundingClientRect();
      if (r.width >= 0.2 && r.height >= 0.2) {
        out.push(r);
      }
    }
    return out;
  }

  /// The boxes a selection covers, per page, in page-box points. Horizontally
  /// the run's box, not the range's rect: that rect follows whatever font the
  /// browser substituted for the layer.
  private selectionBoxes(): Record<string, Box[]> {
    const selection = this.context.selection();
    const byPage: Record<string, Box[]> = {};
    if (!selection || selection.isCollapsed) {
      return byPage;
    }
    const glyphs = this.glyphRects();
    const boxes: ClientBox[] = [];
    for (let r = 0; r < selection.rangeCount; ++r) {
      const range = selection.getRangeAt(r);
      const rects = range.getClientRects();
      const runs = selectedRuns(selection, range);
      for (let i = 0; i < runs.length; ++i) {
        const box = runBox(runs[i], rects, selection, glyphs);
        if (box !== null) {
          boxes.push(box);
        }
      }
      if (runs.length === 0) {
        // no selection layer under it
        for (let k = 0; k < rects.length; ++k) {
          boxes.push(rects[k]);
        }
      }
    }
    joined(boxes).forEach((b) => {
      this.pushBox(byPage, b.left, b.top, b.right, b.bottom);
    });
    return byPage;
  }

  /// One annotation per page the selection covers. `keep` holds the selection,
  /// which the automatic path cannot: the next `selectionchange` re-marks it.
  markSelection(
    type: AnnotationTool | null,
    rgb: AnnotationColor,
    keep: boolean,
  ): boolean {
    if (!type || takesPointer(type)) {
      return false;
    }
    const byPage = this.selectionBoxes();
    let added = false;
    Object.keys(byPage).forEach((index) => {
      this.owner.history.add({
        id: this.owner.history.newId(),
        page: +index,
        type,
        boxes: byPage[index],
        color: rgb.slice() as AnnotationColor,
      });
      added = true;
    });
    if (added) {
      if (!keep) {
        window.getSelection()!.removeAllRanges();
      }
      this.owner.redraw.redraw();
      this.owner.events.changed();
    }
    return added;
  }

  /// Marks the selection once and disarms, if there is anything to mark.
  markOnce(
    type: AnnotationTool | null,
    style?: AnnotationStyle | null,
  ): boolean {
    known(type);
    const rgb =
      style && style.color ? rgbOf(style.color) : this.owner.tools.color;
    if (!this.markSelection(type, rgb, false)) {
      return false;
    }
    this.owner.tools.arm(null);
    return true;
  }
}
