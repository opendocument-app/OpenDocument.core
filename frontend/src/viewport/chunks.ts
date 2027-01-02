// The chunks of the content (`lazy-loading.md`): which are laid out, and the
// scripts that fill them.

import { Part } from "../lifecycle.ts";
import { runChunkScript } from "./chunk-script.ts";
import type { Viewport } from "./viewport.ts";

/// Tells @p observed what comes within a screen of @p root, null where the
/// browser cannot. The document is stated as the root, because a frame from
/// another origin ignores the margin of the implicit one; a browser that takes
/// no document there gets the implicit one.
function observerNear(
  root: Element | Document,
  observed: IntersectionObserverCallback,
) {
  if (typeof IntersectionObserver !== "function") {
    return null;
  }
  const rootMargin = "100% 0px";
  try {
    return new IntersectionObserver(observed, { root, rootMargin });
  } catch {
    return new IntersectionObserver(observed, { rootMargin });
  }
}

export class Chunks extends Part<Viewport> {
  readonly all = this.context.root.getElementsByClassName(
    "odr-chunk",
  ) as HTMLCollectionOf<HTMLElement>;

  // A chunk that names its source has its content in a script of its own,
  // which puts it in through `odr.chunks.fill` (`lazy-loading.md` decision 2).
  // A script loads over HTTP and from a file alike.
  private readonly loads = new WeakMap<Element, Promise<void>>();
  private near: IntersectionObserver | null = null;

  // The browser lays out a chunk within a screen of the viewport, and not one
  // further away, so it holds the layout of a few chunks at a time. A chunk
  // that becomes near says so, because what is in it has no geometry before.
  // A held chunk stays near: something drawn in it reaches past it.
  private setNear(chunk: Element, isNear: boolean) {
    if (isNear) {
      this.load(chunk);
    }
    if (chunk.classList.contains("odr-chunk-near") === isNear) {
      return;
    }
    chunk.classList.toggle("odr-chunk-near", isNear);
    if (isNear) {
      chunk.dispatchEvent(new CustomEvent("odr-chunk-near", { bubbles: true }));
    }
  }

  readonly load = (chunk: Element): Promise<void> => {
    let pending = this.loads.get(chunk);
    if (pending !== undefined) {
      return pending;
    }
    const source = chunk.getAttribute("data-odr-chunk-src");
    if (source === null) {
      return Promise.resolve();
    }
    chunk.setAttribute("data-odr-chunk-loading", "");
    pending = new Promise((resolve, reject) => {
      runChunkScript(this.context, source, (ran) => {
        this.loads.delete(chunk);
        chunk.removeAttribute("data-odr-chunk-loading");
        if (ran && !chunk.hasAttribute("data-odr-chunk-src")) {
          resolve();
        } else {
          reject(new Error(`Could not load chunk: ${source}`));
        }
      });
    });
    this.loads.set(chunk, pending);
    // Viewport loads have no caller waiting; loadAll still sees the rejection.
    pending.catch(() => {});
    return pending;
  };

  private readonly observed = (entries: IntersectionObserverEntry[]) => {
    entries.forEach((entry) => {
      this.setNear(entry.target, entry.isIntersecting);
    });
  };

  // Lays out the chunk that holds @p element. Observed anew, so the observer
  // takes it back once it is far, though it saw no change.
  showChunk(element: Element) {
    const chunk = element.closest(".odr-chunk");
    if (chunk !== null) {
      this.setNear(chunk, true);
      if (this.near !== null) {
        this.near.unobserve(chunk);
        this.near.observe(chunk);
      }
    }
  }

  readonly observe = (chunk: Element) => {
    if (this.near !== null) {
      this.near.observe(chunk);
    } else {
      this.setNear(chunk, true);
    }
  };

  start() {
    this.near = observerNear(
      this.context.port.scroller ?? document,
      this.observed,
    );
    this.context.own(() => {
      if (this.near !== null) {
        this.near.disconnect();
      }
    });
    for (const chunk of this.all) {
      this.observe(chunk);
    }
  }
}
