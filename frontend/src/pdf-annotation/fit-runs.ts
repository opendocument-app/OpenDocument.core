// The runs of the selection layer, in a browser that cannot justify them.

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

function fitChunk(event: Event) {
  const chunk = event.target as Element;
  // any other has no geometry yet
  if (chunk.classList.contains("odr-chunk-near")) {
    fitRuns(chunk);
  }
}

export function startFitRuns() {
  if (!CSS.supports("text-justify", "inter-character")) {
    document.fonts.ready.then(() => {
      document
        .querySelectorAll(".p:not(.odr-chunk), .odr-chunk-near")
        .forEach(fitRuns);
      document.addEventListener("odr-chunk-near", fitChunk);
      document.addEventListener("odr-chunk-filled", fitChunk);
      document.addEventListener("odr-page-change", (event) => {
        const page = document.querySelectorAll(".odr-page")[event.detail.page!];
        if (page !== undefined) {
          fitRuns(page);
        }
      });
    });
  }
}
