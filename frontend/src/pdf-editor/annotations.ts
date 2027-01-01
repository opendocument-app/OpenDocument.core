// Annotations and page edits of a pdf view: `odr.annotation`.

import type { Annotation } from "../../page-api";
import { AddedPages } from "./pages/added-pages.ts";
import { snapshot } from "./copy.ts";
import { isMark } from "./history.ts";
import { Installed } from "../lifecycle.ts";
import { named } from "../indices.ts";
import { Drawing } from "./marks/drawing.ts";
import { Events } from "./events.ts";
import { FitRuns } from "./fit-runs.ts";
import { Gesture } from "./gesture.ts";
import { Handles } from "./marks/handles.ts";
import { History } from "./history.ts";
import { Overlay } from "./marks/overlay.ts";
import { PageBoxes } from "./page-boxes.ts";
import { PageLayout } from "./pages/page-layout.ts";
import { Payload } from "./payload.ts";
import { Pointer } from "./pointer.ts";
import { TextMarks } from "./marks/text-marks.ts";
import { Stamps } from "./marks/stamps.ts";
import { Tools } from "./tools.ts";

export class Annotations extends Installed {
  // first, as `events` starts from what it holds
  readonly history = new History(this);
  readonly addedPages = new AddedPages(this);
  readonly drawing = new Drawing(this);
  readonly events = new Events(this);
  readonly fitRuns = new FitRuns(this);
  readonly gesture = new Gesture(this);
  readonly handles = new Handles(this);
  readonly overlay = new Overlay(this);
  readonly pageBoxes = new PageBoxes(this);
  readonly pageLayout = new PageLayout(this);
  readonly payload = new Payload(this);
  readonly pointer = new Pointer(this);
  readonly stamps = new Stamps(this);
  readonly textMarks = new TextMarks(this);
  readonly tools = new Tools(this);

  start() {
    this.events.start();
    // ahead of `restore`, which on destroy puts the removed pages back first
    this.fitRuns.start();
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
    this.context.port.onResize(this.overlay.redraw);
    // a page that loads replaces what its empty box held, the marks too
    this.context.listen(
      this.context.root,
      "odr-chunk-filled",
      this.overlay.redraw,
    );

    this.tools.applyOptions();

    this.api.annotation = {
      setTool: this.tools.arm,
      getTool: () => this.tools.tool,
      press: (type, style) => {
        if (this.textMarks.markOnce(type, style)) {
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
      recolor: (type, style) => {
        if (
          !this.textMarks.markOnce(type, style) &&
          type &&
          type === this.tools.tool
        ) {
          this.tools.applyStyle(style);
        }
        return this.tools.tool;
      },
      setColor: this.tools.setColor,
      setWidth: this.tools.setWidth,
      setStamp: this.tools.setStamp,
      setOptions: this.tools.setOptions,
      getOptions: () => snapshot(this.tools.options),
      mark: () =>
        this.textMarks.markSelection(this.tools.tool, this.tools.color, true),
      list: () => this.history.pending.filter(isMark).map(snapshot<Annotation>),
      remove: (id) => {
        const left = this.history.pending.filter((a) => a.id !== id);
        if (left.length < this.history.pending.length) {
          this.history.commit(left);
          this.refresh();
        }
      },
      // not while a gesture holds a mark that a step would take
      undo: () => {
        if (this.gesture.held === null && this.history.undo()) {
          this.refresh();
        }
      },
      redo: () => {
        if (this.gesture.held === null && this.history.redo()) {
          this.refresh();
        }
      },
      clear: () => {
        this.gesture.cancel();
        const forgot = this.history.forget();
        this.overlay.redraw();
        this.addedPages.forget();
        if (forgot) {
          this.events.changed();
        }
      },
      getPages: this.payload.keptPages,
      removePage: (index) =>
        this.pageLayout.arrange({ op: "remove", pages: named(index) }),
      movePage: (index, to) =>
        this.pageLayout.arrange({ op: "move", pages: named(index), to }),
      rotatePage: (index, degrees) =>
        this.pageLayout.arrange({
          op: "rotate",
          pages: named(index),
          degrees: degrees ?? 90,
        }),
      insertPage: (index) => this.pageLayout.arrange({ op: "insert", index }),
      copyPage: (index, to) => {
        const pages = named(index);
        return this.pageLayout.arrange({
          op: "copy",
          pages,
          to: to ?? (pages.length > 0 ? pages[pages.length - 1] + 1 : 0),
        });
      },
      insertPages: (index, other) =>
        this.pageLayout.arrange({
          op: "insert",
          index,
          from: this.addedPages.take(other),
        }),
      getAnnotations: this.payload.payload,
    };
  }

  /// Shows and tells what is pending, after a change to it.
  refresh() {
    this.overlay.redraw();
    this.events.changed();
  }

  /// The view as the file has it.
  private restore() {
    this.gesture.cancel();
    this.handles.select(null);
    this.history.forget();
    this.overlay.redraw();
    this.tools.arm(null);
    this.pageLayout.clear();
    this.addedPages.forget();
    this.context.findAll("svg.an").forEach((svg) => svg.remove());
    this.context.root.classList.remove("odr-selecting");
  }
}
