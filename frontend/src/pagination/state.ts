// The pages of a text and how far they are laid out, which every part of the
// pagination works on.

import type { PaginationOptions, PaginationState } from "../../page-api";
import { type DocumentView, type TextMap, odr } from "../odr.ts";

/// A block of the source and how far it is laid out: `views` show its text up
/// to `offset`, `tail` what follows. `collect` makes one without the text,
/// which `layOut` and `update` read before they lay it out.
export interface Item {
  node: HTMLElement;
  map: TextMap;
  text: string;
  offset: number;
  views: HTMLElement[];
  tail: HTMLElement | null;
  /// Whether the rest of it goes on a page of its own.
  needsPage: boolean;
  /// Whether a break follows it, undefined until its style is read.
  after?: boolean;
}

/// Where a page starts.
interface Checkpoint {
  item: Item;
  offset: number;
  pendingBreak: boolean;
}

export interface PageBox {
  node: HTMLElement;
  body: HTMLElement;
  layout: string;
  next: string;
  master: string;
  count: number;
  oversized: boolean;
  checkpoint: Checkpoint;
}

// What the view is made of, which `setUp` finds.
export let view: DocumentView;
export let root: HTMLElement;
export let original: HTMLElement;
export let column: HTMLElement;
export let pending: HTMLElement;
export let options: PaginationOptions;
export let single: boolean;
export const templates: Record<string, HTMLTemplateElement> =
  Object.create(null);

interface Flow {
  active: boolean;
  queue: Item[];
  /// The block in `queue` that goes on a page next.
  index: number;
  pages: PageBox[];
  current: PageBox | null;
  oversized: number;
  pendingBreak: boolean;
  /// The layout of the page to start with.
  restartKey: string;
  replacingPages: number;
  // Until the first pages fill the viewport, at their fit: what shows before
  // is the source unfitted, or a page about to be scaled.
  opening: boolean;
  /// How the source shows without pages.
  wasColumn: boolean;
  wasBackdrop: boolean;
}

export const flow: Flow = {
  active: false,
  queue: [],
  index: 0,
  pages: [],
  current: null,
  oversized: 0,
  pendingBreak: false,
  restartKey: "root",
  replacingPages: 0,
  opening: false,
  wasColumn: false,
  wasBackdrop: false,
};

/// False on a page that has nothing to paginate.
export function setUp(): boolean {
  view = odr.documentView!;
  root = document.querySelector<HTMLElement>("[data-odr-pagination]")!;
  if (!root || !view) return false;
  original = view.source;
  root
    .querySelectorAll<HTMLTemplateElement>("template[data-odr-page-template]")
    .forEach((t) => {
      templates[t.getAttribute("data-odr-page-template")!] = t;
    });
  options = {
    enabled: root.getAttribute("data-odr-pagination") === "true",
    explicitBreaks: root.getAttribute("data-odr-page-breaks") !== "false",
    showPageBorders: root.getAttribute("data-odr-page-borders") !== "false",
    animate: root.getAttribute("data-odr-page-animation") !== "false",
  };
  column = document.createElement("div");
  pending = document.createElement("div");
  column.className = "odr-pages odr-pagination-column";
  pending.className = "odr-pagination-pending";
  column.appendChild(pending);
  root.insertBefore(column, original);
  flow.opening = options.enabled;
  flow.wasColumn = root.classList.contains("odr-pages");
  flow.wasBackdrop =
    flow.wasColumn && document.body.classList.contains("odr-background");
  single = document.body.getAttribute("data-odr-page-layout") === "single";
  return true;
}

export function state(): PaginationState {
  return {
    enabled: options.enabled,
    active: flow.active,
    complete: flow.active && flow.index === flow.queue.length,
    pageCount: flow.pages.length,
    processedBlocks: flow.index,
    totalBlocks: flow.queue.length,
    oversizedPages: flow.oversized,
  };
}

export function report() {
  const detail = state();
  document.body.dispatchEvent(
    new CustomEvent("odr-pagination-change", { bubbles: true, detail }),
  );
  if (flow.opening && !flow.active) reveal();
  if (typeof odr.onPaginationChange === "function")
    odr.onPaginationChange(detail);
}

function reveal() {
  flow.opening = false;
  root.classList.add("odr-pagination-shown");
}

// A pass that throws while opening shows what it leaves, not nothing until
// the stylesheet's fallback.
export function revealing<A extends unknown[]>(
  pass: (...args: A) => void,
): (...args: A) => void {
  return function (...args) {
    try {
      return pass(...args);
    } catch (error) {
      if (flow.opening) reveal();
      throw error;
    }
  };
}
