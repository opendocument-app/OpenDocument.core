// Annotations and page edits of a pdf view: `odr.annotation`.

import type { Annotation } from "../../page-api";
import { AddedPages } from "./added-pages.ts";
import { snapshot } from "./copy.ts";
import { isMark } from "./history.ts";
import { Installed } from "../lifecycle.ts";
import { named } from "../several.ts";
import { Drawing } from "./drawing.ts";
import { Events } from "./events.ts";
import { FitRuns } from "./fit-runs.ts";
import { Handles } from "./handles.ts";
import { History } from "./history.ts";
import { Live } from "./live.ts";
import { Overlay } from "./overlay.ts";
import { PageBoxes } from "./page-boxes.ts";
import { PageLayout } from "./page-layout.ts";
import { Payload } from "./payload.ts";
import { Pointer } from "./pointer.ts";
import { Redraw } from "./redraw.ts";
import { TextMarks } from "./selection.ts";
import { Stamps } from "./stamps.ts";
import { Tools } from "./tools.ts";

export class Annotations extends Installed {
  // first, as `events` starts from what it holds
  readonly history = new History(this);
  readonly addedPages = new AddedPages(this);
  readonly drawing = new Drawing(this);
  readonly events = new Events(this);
  readonly fitRuns = new FitRuns(this);
  readonly handles = new Handles(this);
  readonly live = new Live(this);
  readonly overlay = new Overlay(this);
  readonly pageBoxes = new PageBoxes(this);
  readonly pageLayout = new PageLayout(this);
  readonly payload = new Payload(this);
  readonly pointer = new Pointer(this);
  readonly redraw = new Redraw(this);
  readonly selection = new TextMarks(this);
  readonly stamps = new Stamps(this);
  readonly tools = new Tools(this);

  start() {
    this.events.start();
    // ahead of `restore`, which on destroy puts the removed pages back first
    this.fitRuns.startFitRuns();
    this.context.own(() => this.restore());

    this.context.listen(document, "pointerdown", this.pointer.onPointerDown);
    this.context.listen(document, "pointermove", this.pointer.onPointerMove);
    this.context.listen(document, "pointerup", this.pointer.onPointerUp);
    this.context.listen(document, "pointercancel", this.pointer.onPointerUp);
    this.context.listen(
      document,
      "selectionchange",
      this.pointer.onSelectionChange,
    );
    this.context.port.onResize(this.redraw.redraw);
    // a page that loads replaces what its empty box held, the marks too
    this.context.listen(
      this.context.root,
      "odr-chunk-filled",
      this.redraw.redraw,
    );

    this.tools.applyOptions();

    this.api.annotation = {
      /// null, "highlight", "underline", "strikeOut", "squiggly", "ink",
      /// "stamp", which needs a stamp set, or "eraser", which takes each mark it
      /// touches whole.
      setTool: this.tools.arm,
      getTool: () => this.tools.tool,
      /// A tool button: marks a selection once, else arms @p type or disarms
      /// it. @p style is `{color, width}`. Answers the tool left armed.
      press: (type, style) => {
        if (this.selection.markOnce(type, style)) {
          return this.tools.tool;
        }
        if (type && type === this.tools.tool) {
          this.tools.arm(null);
        } else {
          this.tools.applyStyle(style);
          this.tools.arm(type);
        }
        return this.tools.tool;
      },
      /// Marks a selection once, as `press` does, else restyles @p type if it is
      /// armed. Answers the tool left armed.
      recolor: (type, style) => {
        if (
          !this.selection.markOnce(type, style) &&
          type &&
          type === this.tools.tool
        ) {
          this.tools.applyStyle(style);
        }
        return this.tools.tool;
      },
      /// DeviceRGB, each component in [0, 1].
      setColor: this.tools.setColor,
      setWidth: this.tools.setWidth,
      /// What the "stamp" tool places, such as a signature the host keeps:
      /// `{strokes: [[x0, y0, x1, y1, ...], ...]}`, y-down, in any unit, since
      /// only its proportions count. A tap places it, or a drag sizes it; it is
      /// written as ink in the pen's colour and width. It can be dragged and
      /// sized by the handles it shows, which a tap on it brings back, in a
      /// file opened later too. Null disarms it.
      setStamp: this.tools.setStamp,
      /// Merged into what is set; an unknown key throws.
      setOptions: this.tools.setOptions,
      getOptions: () => snapshot(this.tools.options),
      /// Marks the selection with the armed tool, and answers whether anything
      /// was added. The selection is left standing.
      mark: () =>
        this.selection.markSelection(this.tools.tool, this.tools.color, true),
      /// Snapshot of pending annotations, newest last, in page-box points.
      list: () => this.history.pending.filter(isMark).map(snapshot<Annotation>),
      remove: (id) => {
        const left = this.history.pending.filter((a) => a.id !== id);
        if (left.length < this.history.pending.length) {
          this.history.commit(left);
          this.redraw.redraw();
          this.events.changed();
        }
      },
      /// Takes back the last change, a removed or erased mark too.
      undo: () => {
        if (this.live.livePointer() === null && this.history.undo()) {
          this.redraw.redraw();
          this.events.changed();
        }
      },
      /// Brings back what `undo` took last, until anything else changes.
      redo: () => {
        if (this.live.livePointer() === null && this.history.redo()) {
          this.redraw.redraw();
          this.events.changed();
        }
      },
      /// Drops what is pending and the history with it.
      clear: () => {
        this.live.drop();
        const forgot = this.history.forget();
        this.redraw.redraw();
        this.addedPages.forget();
        if (forgot) {
          this.events.changed();
        }
      },
      /// The pages in order: `{page, rotate}` for a page of the document, its
      /// `data-odr-page`, with `source` for one of another pdf, or
      /// `{blank: true, rotate}`; `rotate` is the degrees clockwise turned here.
      /// The page ops take an index into this list, all but the inserts also a
      /// list of them, count in
      /// `onAnnotationChange` and undo like a mark; each answers whether it
      /// changed anything.
      getPages: this.payload.keptPages,
      /// Not the last page of the document's own, which `onAnnotationRefused`
      /// tells.
      removePage: (index) =>
        this.pageLayout.arrange({ op: "remove", pages: named(index) }),
      /// @p to is the index the page ends at, or the first of several, which
      /// land together in the order they are in.
      movePage: (index, to) =>
        this.pageLayout.arrange({ op: "move", pages: named(index), to }),
      /// @p degrees clockwise, a multiple of 90; 90 when unstated.
      rotatePage: (index, degrees) =>
        this.pageLayout.arrange({
          op: "rotate",
          pages: named(index),
          degrees: degrees ?? 90,
        }),
      /// A blank page at @p index, the shape of the page before it.
      insertPage: (index) => this.pageLayout.arrange({ op: "insert", index }),
      /// A page again, behind the last of @p index when @p to is unstated. It
      /// shows the marks of the page and takes none of its own.
      copyPage: (index, to) => {
        const pages = named(index);
        return this.pageLayout.arrange({
          op: "copy",
          pages,
          to: to ?? (pages.length > 0 ? pages[pages.length - 1] + 1 : 0),
        });
      },
      /// The pages of another pdf, out of the fragment it was rendered as.
      insertPages: (index, other) =>
        this.pageLayout.arrange({
          op: "insert",
          index,
          from: this.addedPages.take(other),
        }),
      /// The payload `PdfFile::annotate` takes, in pdf user space.
      /// Version 2, with the pages to keep in order, once a page op has run or
      /// where only some pages are asked for, an index or a list of them.
      /// Version 3 with pages of other pdfs.
      getAnnotations: this.payload.payload,
    };
  }

  /// The view as the file has it.
  private restore() {
    this.live.drop();
    this.handles.select(null);
    this.history.forget();
    this.redraw.redraw();
    this.tools.arm(null);
    this.pageLayout.clear();
    this.addedPages.forget();
    this.context.findAll("svg.an").forEach((svg) => svg.remove());
    this.context.root.classList.remove("odr-selecting");
  }
}
