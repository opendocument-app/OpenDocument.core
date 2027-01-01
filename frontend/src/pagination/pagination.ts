// The pages of a text and how far they are laid out, which every part of the
// pagination works on. The source DOM never becomes a page fragment.

import type { PaginationOptions, PaginationState } from "../../page-api";
import { type DocumentView, type TextMap } from "../odr.ts";
import { Installed } from "../lifecycle.ts";
import { Clipboard } from "./clipboard.ts";
import { Edits } from "./edits.ts";
import { Fill } from "./fill.ts";
import { Wiring } from "./wiring.ts";
import { Passes } from "./passes.ts";
import { Tails } from "./tails.ts";
import { Place } from "./place.ts";
import { Source } from "./source.ts";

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
export interface Checkpoint {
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

export class Pagination extends Installed {
  // What the view is made of.
  readonly view: DocumentView = this.parts.documentView!;

  readonly root: HTMLElement = this.context.find<HTMLElement>(
    "[data-odr-pagination]",
  )!;

  readonly original: HTMLElement = this.view.source;
  readonly column: HTMLElement = document.createElement("div");
  readonly pending: HTMLElement = document.createElement("div");

  readonly options: PaginationOptions = {
    enabled: this.root.getAttribute("data-odr-pagination") === "true",
    explicitBreaks: this.root.getAttribute("data-odr-page-breaks") !== "false",
    showPageBorders:
      this.root.getAttribute("data-odr-page-borders") !== "false",
    animate: this.root.getAttribute("data-odr-page-animation") !== "false",
  };

  readonly single: boolean =
    this.context.root.getAttribute("data-odr-page-layout") === "single";

  readonly templates: Record<string, HTMLTemplateElement> = Object.create(null);

  readonly flow: Flow = {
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

  readonly clipboard = new Clipboard(this);
  readonly edits = new Edits(this);
  readonly fill = new Fill(this);
  readonly wiring = new Wiring(this);
  readonly passes = new Passes(this);
  readonly tails = new Tails(this);
  readonly place = new Place(this);
  readonly source = new Source(this);

  start() {
    this.setUp();
    this.context.own(() => this.close());
    this.wiring.start();
  }

  /// Shows the source as it was.
  private close() {
    this.passes.stop();
    this.passes.pause();
    this.column.remove();
    this.root.classList.remove(
      "odr-pagination-borders",
      "odr-pagination-animate",
    );
    // the stylesheet hides a text that is to be paginated until it has this
    this.root.classList.toggle(
      "odr-pagination-shown",
      this.root.getAttribute("data-odr-pagination") === "true",
    );
  }

  private setUp() {
    this.root
      .querySelectorAll<HTMLTemplateElement>("template[data-odr-page-template]")
      .forEach((t) => {
        this.templates[t.getAttribute("data-odr-page-template")!] = t;
      });
    this.column.className = "odr-pages odr-pagination-column";
    this.pending.className = "odr-pagination-pending";
    this.column.appendChild(this.pending);
    this.root.insertBefore(this.column, this.original);
    this.root.classList.remove("odr-pagination-shown");
    this.flow.opening = this.options.enabled;
    this.flow.wasColumn = this.root.classList.contains("odr-pages");
    this.flow.wasBackdrop =
      this.flow.wasColumn &&
      this.context.root.classList.contains("odr-background");
  }

  readonly state = (): PaginationState => ({
    enabled: this.options.enabled,
    active: this.flow.active,
    shown: !this.flow.opening,
    busy: this.passes.isBusy(),
    complete: this.flow.active && this.flow.index === this.flow.queue.length,
    pageCount: this.flow.pages.length,
    processedBlocks: this.flow.index,
    totalBlocks: this.flow.queue.length,
    oversizedPages: this.flow.oversized,
  });

  report() {
    this.context.dispatch("odr-pagination-change", this.state());
    if (this.flow.opening && !this.flow.active) {
      this.reveal();
    }
    this.tell();
  }

  /// Tells the host the state, where nothing changed for the page itself.
  tell() {
    this.context.emit("onPaginationChange", this.state());
  }

  private reveal() {
    this.flow.opening = false;
    this.root.classList.add("odr-pagination-shown");
  }

  // A pass that throws while opening shows what it leaves, not nothing until
  // the stylesheet's fallback.
  revealing<A extends unknown[]>(
    pass: (...args: A) => void,
  ): (...args: A) => void {
    return (...args) => {
      try {
        return pass(...args);
      } catch (error) {
        if (this.flow.opening) {
          this.reveal();
        }
        throw error;
      }
    };
  }
}
