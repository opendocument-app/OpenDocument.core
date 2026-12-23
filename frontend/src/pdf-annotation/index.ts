// Annotations and page edits of a pdf view: `odr.annotation`.

import type { Annotation } from "../../page-api";
import { odr } from "../odr.ts";
import { snapshot } from "./copy.ts";
import { changed } from "./events.ts";
import { startFitRuns } from "./fit-runs.ts";
import { commit, forget, isMark, pending, redo, undo } from "./history.ts";
import { live, livePointer } from "./live.ts";
import { arrange } from "./page-layout.ts";
import { keptPages, payload } from "./payload.ts";
import {
  onPointerDown,
  onPointerMove,
  onPointerUp,
  onSelectionChange,
} from "./pointer.ts";
import { redraw } from "./redraw.ts";
import { markOnce, markSelection } from "./selection.ts";
import {
  applyOptions,
  applyStyle,
  arm,
  color,
  options,
  setColor,
  setOptions,
  setStamp,
  setWidth,
  tool,
} from "./tools.ts";

startFitRuns();

document.addEventListener("pointerdown", onPointerDown);
document.addEventListener("pointermove", onPointerMove);
document.addEventListener("pointerup", onPointerUp);
document.addEventListener("pointercancel", onPointerUp);
document.addEventListener("selectionchange", onSelectionChange);
window.addEventListener("resize", redraw);
// a page that loads replaces what its empty box held, the marks too
document.addEventListener("odr-chunk-filled", redraw);

applyOptions();

odr.annotation = {
  /// null, "highlight", "underline", "strikeOut", "squiggly", "ink",
  /// "stamp", which needs a stamp set, or "eraser", which takes each mark it
  /// touches whole.
  setTool: arm,
  getTool() {
    return tool;
  },
  /// A tool button: marks a selection once, else arms @p type or disarms
  /// it. @p style is `{color, width}`. Answers the tool left armed.
  press(type, style) {
    if (markOnce(type, style)) {
      return tool;
    }
    if (type && type === tool) {
      arm(null);
    } else {
      applyStyle(style);
      arm(type);
    }
    return tool;
  },
  /// Marks a selection once, as `press` does, else restyles @p type if it is
  /// armed. Answers the tool left armed.
  recolor(type, style) {
    if (!markOnce(type, style) && type && type === tool) {
      applyStyle(style);
    }
    return tool;
  },
  /// DeviceRGB, each component in [0, 1].
  setColor,
  setWidth,
  /// What the "stamp" tool places, such as a signature the host keeps:
  /// `{strokes: [[x0, y0, x1, y1, ...], ...]}`, y-down, in any unit, since
  /// only its proportions count. A tap places it, or a drag sizes it; it is
  /// written as ink in the pen's colour and width. It can be dragged and
  /// sized by the handles it shows, which a tap on it brings back, in a
  /// file opened later too. Null disarms it.
  setStamp,
  /// Merged into what is set; an unknown key throws.
  setOptions,
  getOptions() {
    return snapshot(options);
  },
  /// Marks the selection with the armed tool, and answers whether anything
  /// was added. The selection is left standing.
  mark() {
    return markSelection(tool, color, true);
  },
  /// Snapshot of pending annotations, newest last, in page-box points.
  list() {
    return pending.filter(isMark).map(snapshot<Annotation>);
  },
  remove(id) {
    const left = pending.filter((a) => a.id !== id);
    if (left.length < pending.length) {
      commit(left);
      redraw();
      changed();
    }
  },
  /// Takes back the last change, a removed or erased mark too.
  undo() {
    if (livePointer() === null && undo()) {
      redraw();
      changed();
    }
  },
  /// Brings back what `undo` took last, until anything else changes.
  redo() {
    if (livePointer() === null && redo()) {
      redraw();
      changed();
    }
  },
  /// Drops what is pending and the history with it.
  clear() {
    live.placing = null;
    live.erasing = null;
    const forgot = forget();
    redraw();
    if (forgot) {
      changed();
    }
  },
  /// The pages in order: `{page, rotate}` for a page of the document, its
  /// `data-odr-page`, or `{blank: true, rotate}`; `rotate` is the degrees
  /// clockwise turned here. The page ops take an index into this list,
  /// count in `onAnnotationChange` and undo like a mark; each answers
  /// whether it changed anything.
  getPages: keptPages,
  /// Not the last page of the document's own, which `onAnnotationRefused`
  /// tells.
  removePage(index) {
    return arrange({ op: "remove", index });
  },
  /// @p to is the index the page ends at.
  movePage(index, to) {
    return arrange({ op: "move", index, to });
  },
  /// @p degrees clockwise, a multiple of 90; 90 when unstated.
  rotatePage(index, degrees) {
    return arrange({
      op: "rotate",
      index,
      degrees: degrees === undefined ? 90 : degrees,
    });
  },
  /// A blank page at @p index, the shape of the page before it.
  insertPage(index) {
    return arrange({ op: "insert", index });
  },
  /// The payload `PdfFile::annotate` takes, in pdf user space.
  /// Version 2, with the pages to keep in order, once a page op has run.
  getAnnotations: payload,
};
