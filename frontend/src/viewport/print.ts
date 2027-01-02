// What a print waits for.

import type { PrintReadyDetail } from "../../page-api";
import { timeLimit } from "./time-limit.ts";
import { Part, type Stop } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

function imageLoaded(image: HTMLImageElement): Promise<Event | void> {
  image.loading = "eager";
  return new Promise((resolve) => {
    if (image.complete) {
      resolve();
      return;
    }
    image.addEventListener("load", resolve, { once: true });
    image.addEventListener("error", resolve, { once: true });
  });
}

export class Print extends Part<Viewport> {
  private widen: Stop | null = null;

  // Lays out every chunk, and off screen the pages `single` hides, until the
  // returned element is removed: a font loads once a layout asks for it.
  private layOutAll(): HTMLStyleElement {
    const style = document.createElement("style");
    style.textContent =
      "@media screen{.odr-chunk{content-visibility:visible!important}" +
      "[data-odr-page-current] .odr-page:not(.odr-page-current){" +
      "display:block!important;position:fixed!important;left:-99999px!important}}";
    document.head.appendChild(style);
    void this.owner.body.offsetHeight;
    return style;
  }

  /// The sheet of a page that pagination made: its box has the margins, and
  /// leaves out the one at the foot, which could take a second, empty sheet.
  private paginatedSheet(page: HTMLElement): string {
    const inner = page.querySelector<HTMLElement>(
      ":scope > .odr-pagination-inner",
    );
    if (inner === null) {
      return "";
    }
    const height = page.style.height;
    const margin = inner.style.marginBottom;
    return (
      (this.context.whole ? "@page{margin:0}" : "") +
      (height && height !== "auto" && margin
        ? `@media print{.odr-page-printed{height:calc(${height} - ${margin})!important}` +
          ".odr-page-printed>.odr-pagination-inner{margin-bottom:0!important}}"
        : "")
    );
  }

  /// Has a print show the page at @p index alone, once it is there, until it is
  /// over, or with @p keep until the next call; null for every page.
  private narrow(index: number | null, keep: boolean) {
    this.widen?.();
    if (index === null) {
      return;
    }
    const style = document.createElement("style");
    let page: HTMLElement | null = null;
    const mark = () => {
      const now = this.owner.pageList[index] as HTMLElement | undefined;
      if (page?.isConnected || now === undefined) {
        return;
      }
      page = now;
      page.classList.add("odr-page-printed");
      this.owner.body.setAttribute("data-odr-print-page", "");
      style.textContent =
        "@media print{[data-odr-print-page] .odr-page:not(.odr-page-printed){" +
        "display:none!important}" +
        ".odr-page-printed{break-before:auto!important;" +
        "break-after:auto!important}}" +
        this.paginatedSheet(page);
      document.head.appendChild(style);
    };
    mark();
    const stops = [
      // a relayout replaces the page
      this.context.listen(this.context.root, "odr-pagination-change", mark),
      this.context.own(() => {
        style.remove();
        this.owner.body.removeAttribute("data-odr-print-page");
        page?.classList.remove("odr-page-printed");
      }),
    ];
    if (!keep) {
      stops.push(
        this.context.listen(window, "afterprint", () => this.widen?.()),
      );
    }
    this.widen = () => {
      this.widen = null;
      stops.forEach((stop) => stop());
      this.context.dispatch("odr-page-print", { page: -1 });
    };
    this.context.dispatch("odr-page-print", { page: index });
  }

  /// Resolves once pagination has filled the page at @p index, or has no such
  /// page.
  private filled(index: number | null): Promise<void> {
    const over = () => {
      const state = this.api.pagination?.getState();
      return (
        index === null ||
        !state?.active ||
        state.complete ||
        this.owner.pageList.length > index + 1
      );
    };
    if (over()) {
      return Promise.resolve();
    }
    return new Promise((resolve) => {
      const stop = this.context.listen(
        this.context.root,
        "odr-pagination-change",
        () => {
          if (over()) {
            stop();
            resolve();
          }
        },
      );
    });
  }

  offer() {
    // Loads what a print needs, as `beforeprint` cannot wait for it: every
    // chunk, and the fonts and images of the page. Always resolves, and reports
    // to `odr.onPrintReady`, at the latest after `timeout` milliseconds (30000):
    // `{complete}`, false where a chunk did not load or the time ran out. An
    // image or a font that fails to load does not count. With `page`, the print
    // shows that one alone and loads no other, with `keep` also after an
    // `afterprint`.
    this.api.preparePrint = (options) => {
      const index = options?.page ?? null;
      this.narrow(index, options?.keep === true);
      const widen = this.widen;
      const pageOf = () =>
        index === null ? null : (this.owner.pageList[index] ?? null);
      const load = () => {
        const page = pageOf();
        return Promise.all(
          Array.from(this.owner.chunks.all)
            .filter((chunk) => index === null || page?.contains(chunk))
            .map((chunk) =>
              this.owner.chunks.load(chunk).then(
                () => true,
                () => false,
              ),
            ),
        );
      };
      let layout: HTMLStyleElement | null = null;
      let over = false;
      let stop: Stop;
      const loaded = this.filled(index)
        .then(load)
        .then((results) => {
          if (over) {
            return false;
          }
          layout = this.layOutAll();
          const waits: Promise<unknown>[] = Array.from(
            (pageOf() ?? this.owner.body).querySelectorAll("img"),
            imageLoaded,
          );
          if (document.fonts?.ready) {
            waits.push(document.fonts.ready);
            // WebKit before 27 can be `ready` while one loads
            document.fonts.forEach((font) => {
              if (font.status === "loading") {
                waits.push(font.loaded.catch(() => {}));
              }
            });
          }
          return Promise.all(waits).then(
            () =>
              (index === null || pageOf() !== null) && !results.includes(false),
          );
        });
      const late = new Promise<boolean>((resolve) => {
        const stopTimer = this.context.timeout(
          () => resolve(false),
          timeLimit(options),
        );
        stop = this.context.own(() => {
          stopTimer();
          resolve(false);
        });
      });
      return Promise.race([loaded, late]).then((complete) => {
        stop();
        over = true;
        if (layout !== null) {
          layout.remove();
        }
        // all print where there is no such page
        if (index !== null && pageOf() === null && this.widen === widen) {
          widen?.();
        }
        const detail: PrintReadyDetail = { complete };
        this.context.emit("onPrintReady", detail);
        return detail;
      });
    };
  }
}
