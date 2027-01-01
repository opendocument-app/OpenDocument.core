// Progressive page projection. The source DOM never becomes a page fragment.

import type { PaginationOptions } from "../../page-api";
import { type ChangeRecord } from "./edits.ts";
import { Part } from "../lifecycle.ts";
import { Room } from "../port.ts";
import type { Pagination } from "./pagination.ts";

export class Calls extends Part<Pagination> {
  private get passes() {
    return this.owner.passes;
  }

  private readonly loadedImages = new Set<string>();

  start() {
    this.owner.view.connect({
      active: () => this.owner.flow.active,
      point: this.owner.place.projectedPoint,
      reach: this.passes.reach,
      update: this.owner.edits.update,
      pause: this.passes.pause,
    });
    this.api.pagination = {
      getOptions: () => ({ ...this.owner.options }),
      getState: this.owner.state,
      setOptions: (value) => {
        Object.keys(value).forEach((key) => {
          if (
            !Object.prototype.hasOwnProperty.call(this.owner.options, key) ||
            typeof value[key as keyof PaginationOptions] !== "boolean"
          ) {
            throw new TypeError(`invalid pagination option: ${key}`);
          }
        });
        const reflow =
          (value.enabled !== undefined &&
            value.enabled !== this.owner.options.enabled) ||
          (value.explicitBreaks !== undefined &&
            value.explicitBreaks !== this.owner.options.explicitBreaks);
        Object.assign(this.owner.options, value);
        this.passes.decorations();
        if (reflow) {
          this.passes.layOut();
        }
        return this.owner.state();
      },
      refresh: this.passes.layOut,
      // Lays the pages out anew around @p change, a change of the text's
      // style, keeping the text at the top of the viewport there.
      restyle: (change) => {
        if (!this.owner.flow.active) {
          change();
          return;
        }
        this.passes.leaving();
        const all: ChangeRecord = {
          type: "attributes",
          target: this.owner.original,
        };
        this.owner.edits.update([all], this.owner.view.capture(), change);
      },
      getPages: () =>
        this.owner.flow.pages.map((p) => ({
          layout: p.layout,
          width: p.node.offsetWidth,
          height: p.node.offsetHeight,
          oversized: p.oversized,
        })),
    };
    this.context.listen(this.context.root, "odr-page-change", (event) => {
      this.passes.showPage(event.detail.page);
    });
    this.context.listen(this.context.root, "odr-page-wanted", (event) => {
      this.passes.wantPage(event.detail.page);
    });
    this.context.listen(this.context.root, "odr-page-print", (event) => {
      this.passes.printPage(event.detail.page);
    });
    this.context.listen(this.context.root, "odr-search-state", (event) => {
      this.passes.suspended.searching = event.detail.active;
      if (this.passes.suspended.searching) {
        this.passes.stop();
        this.owner.report();
      } else {
        this.passes.restartLater(0);
      }
    });
    this.context.listen(document, "copy", this.owner.clipboard.copy);
    this.context.listen(document, "cut", (event) => {
      if (
        !this.api.editing ||
        !this.api.editing.isEnabled() ||
        !this.owner.clipboard.copy(event)
      ) {
        return;
      }
      this.context.root.dispatchEvent(
        new InputEvent("beforeinput", {
          bubbles: true,
          cancelable: true,
          inputType: "deleteByCut",
        }),
      );
    });
    const port = this.context.port;
    port.onScroll(this.passes.schedule);
    const room = new Room(port, () =>
      this.context.whole ? port.width : port.room,
    );
    port.onResize(() => {
      // A soft keyboard changes only the height, which no page depends on.
      if (!room.changed) {
        return this.passes.schedule();
      }
      room.take();
      this.passes.invalidate();
    });
    this.context.listen(
      this.owner.root,
      "load",
      (event) => {
        const image = event.target as HTMLImageElement;
        if (image.tagName !== "IMG") {
          return;
        }
        const key = `${image.currentSrc}:${image.naturalWidth}:${image.naturalHeight}`;
        if (!this.loadedImages.has(key)) {
          this.loadedImages.add(key);
          this.passes.invalidate();
        }
      },
      true,
    );
    if (document.fonts) {
      // `ready` resolves at load also when no font was pending
      if (document.fonts.status === "loading") {
        document.fonts.ready.then(this.passes.invalidate);
      }
      this.context.listen(
        document.fonts,
        "loadingdone",
        this.passes.invalidate,
      );
    }
    this.context.listen(window, "beforeprint", () => {
      // `preparePrint` chose one of the pages
      if (this.owner.column.querySelector(".odr-page-printed") !== null) {
        return;
      }
      this.passes.suspended.printing = true;
      this.passes.stop();
      this.owner.report();
    });
    this.context.listen(window, "afterprint", () => {
      if (!this.passes.suspended.printing) {
        return;
      }
      this.passes.suspended.printing = false;
      this.passes.layOut();
    });
    // after the scripts that follow, which listen to the first pass, unless a
    // host started it already
    if (document.readyState === "loading") {
      this.context.listen(document, "DOMContentLoaded", this.passes.open);
    } else {
      this.passes.layOut();
    }
  }
}
