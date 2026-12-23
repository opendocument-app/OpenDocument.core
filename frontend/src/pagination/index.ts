// Progressive page projection. The source DOM never becomes a page fragment.

import type { PaginationOptions } from "../../page-api";
import { odr } from "../odr.ts";
import { copy } from "./clipboard.ts";
import { type ChangeRecord, update } from "./edits.ts";
import {
  decorations,
  invalidate,
  layOut,
  leaving,
  open,
  pause,
  reach,
  restartLater,
  schedule,
  showPage,
  stop,
  suspended,
  wantPage,
} from "./passes.ts";
import { projectedPoint } from "./place.ts";
import {
  flow,
  options,
  original,
  report,
  root,
  setUp,
  state,
  view,
} from "./state.ts";

const loadedImages = new Set<string>();

function start() {
  if (!setUp()) return;
  view.connect({
    active() {
      return flow.active;
    },
    point: projectedPoint,
    reach,
    update,
    pause,
  });
  odr.pagination = {
    getOptions() {
      return Object.assign({}, options);
    },
    getState: state,
    setOptions(value) {
      Object.keys(value).forEach((key) => {
        if (
          !Object.prototype.hasOwnProperty.call(options, key) ||
          typeof value[key as keyof PaginationOptions] !== "boolean"
        )
          throw new TypeError(`invalid pagination option: ${key}`);
      });
      const reflow =
        (value.enabled !== undefined && value.enabled !== options.enabled) ||
        (value.explicitBreaks !== undefined &&
          value.explicitBreaks !== options.explicitBreaks);
      Object.assign(options, value);
      decorations();
      if (reflow) layOut();
      return state();
    },
    refresh: layOut,
    // Lays the pages out anew around @p change, a change of the text's
    // style, keeping the text at the top of the viewport there.
    restyle(change) {
      if (!flow.active) {
        change();
        return;
      }
      leaving();
      const all: ChangeRecord = { type: "attributes", target: original };
      update([all], view.capture(), change);
    },
    getPages() {
      return flow.pages.map((p) => ({
        layout: p.layout,
        width: p.node.offsetWidth,
        height: p.node.offsetHeight,
        oversized: p.oversized,
      }));
    },
  };
  document.addEventListener("odr-page-change", (event) => {
    showPage(event.detail.page);
  });
  document.addEventListener("odr-page-wanted", (event) => {
    wantPage(event.detail.page);
  });
  document.addEventListener("odr-search-state", (event) => {
    suspended.searching = event.detail.active;
    if (suspended.searching) {
      stop();
      report();
    } else restartLater(0);
  });
  document.addEventListener("copy", copy);
  document.addEventListener("cut", (event) => {
    if (!odr.editing || !odr.editing.isEnabled() || !copy(event)) return;
    document.body.dispatchEvent(
      new InputEvent("beforeinput", {
        bubbles: true,
        cancelable: true,
        inputType: "deleteByCut",
      }),
    );
  });
  window.addEventListener("scroll", schedule, { passive: true });
  let width = window.innerWidth;
  window.addEventListener("resize", () => {
    // A soft keyboard changes only the height, which no page depends on.
    if (window.innerWidth === width) return schedule();
    width = window.innerWidth;
    invalidate();
  });
  root.addEventListener(
    "load",
    (event) => {
      const image = event.target as HTMLImageElement;
      if (image.tagName !== "IMG") return;
      const key = `${image.currentSrc}:${image.naturalWidth}:${image.naturalHeight}`;
      if (!loadedImages.has(key)) {
        loadedImages.add(key);
        invalidate();
      }
    },
    true,
  );
  if (document.fonts) {
    // `ready` resolves at load also when no font was pending
    if (document.fonts.status === "loading")
      document.fonts.ready.then(invalidate);
    document.fonts.addEventListener("loadingdone", invalidate);
  }
  window.addEventListener("beforeprint", () => {
    suspended.printing = true;
    stop();
    report();
  });
  window.addEventListener("afterprint", () => {
    suspended.printing = false;
    layOut();
  });
  // after the scripts that follow, which listen to the first pass, unless a
  // host started it already
  if (document.readyState === "loading")
    document.addEventListener("DOMContentLoaded", open);
  else layOut();
}

start();
