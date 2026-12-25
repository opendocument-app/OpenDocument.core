// The runs of the selection layer, in a browser that cannot justify them.

import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

/// Fits the runs of the selection layer in @p root to their glyphs by letter
/// spacing, where the `text-justify` that does it is missing: there a run's
/// spaces take all the width it lacks, and a mark sits beside its word.
function fitRuns(root: Element) {
  if (root.getClientRects().length === 0) {
    return;
  }
  const runs = Array.from(
    root.querySelectorAll<HTMLElement>(".sel .sr:not([style])"),
  );
  function widths(): number[] {
    return runs.map((run) => parseFloat(getComputedStyle(run).width));
  }
  const stated = widths();
  runs.forEach((run) => {
    run.style.width = "auto";
  });
  const natural = widths();
  runs.forEach((run, i) => {
    const spacing = (stated[i] - natural[i]) / run.textContent.length;
    run.style.width = "";
    run.style.letterSpacing = `${spacing}px`;
  });
}

function unfit(run: HTMLElement) {
  run.style.letterSpacing = "";
  if (run.style.length === 0) {
    run.removeAttribute("style");
  }
}

function fitChunk(event: Event) {
  const chunk = event.target as Element;
  // any other has no geometry yet
  if (chunk.classList.contains("odr-chunk-near")) {
    fitRuns(chunk);
  }
}

export class FitRuns extends Part<Annotations> {
  // whether the browser needs it, once the fonts are there
  private fitting = false;

  /// Fits @p page, which was not in the document as it opened, once it is.
  fit(page: Element) {
    if (this.fitting) {
      document.fonts.ready.then(() => {
        if (!this.context.ended && page.isConnected) {
          fitRuns(page);
        }
      });
    }
  }

  startFitRuns() {
    if (CSS.supports("text-justify", "inter-character")) {
      return;
    }
    const root = this.context.root;
    this.context.own(() => {
      this.context.findAll(".sel .sr[style]").forEach(unfit);
    });
    document.fonts.ready.then(() => {
      if (this.context.ended) {
        return;
      }
      this.fitting = true;
      this.context
        .findAll(".p:not(.odr-chunk), .odr-chunk-near")
        .forEach(fitRuns);
      this.context.listen(root, "odr-chunk-near", fitChunk);
      this.context.listen(root, "odr-chunk-filled", fitChunk);
      this.context.listen(root, "odr-page-change", (event) => {
        const page = this.context.findAll(".odr-page")[event.detail.page!];
        if (page !== undefined) {
          fitRuns(page);
        }
      });
    });
  }
}
